'use strict';
const test = require('node:test'), assert = require('node:assert/strict'), { spawnSync } = require('node:child_process');
const { generate } = require('../resources/blocks/zmrobo-generator.js'), catalog = require('../resources/blocks/zmrobo-catalog.json');
const fs = require('node:fs'), path = require('node:path'), vm = require('node:vm');
const l = value => ({ type: 'literal', value }), v = id => ({ type: 'variable', id }), op = (a, o, b) => ({ type: 'binary', left: a, op: o, right: b });
const p = (body = [], variables = [], functions = []) => ({ version: 1, controller: 'E6', body, variables, functions });
const variable = (id, name, initial = 0) => ({ id, name, initial });
test('2D E6 blocks allow LCD clear, font, and coordinate output', () => {
    const body = [
        ['rcu.SetLCDClear', [31]],
        ['rcu.SetFontSize', [2]],
        ['rcu.SetDisplayStringXY', [10, 20, 'HELLO', 65504, 0, 0]],
        ['rcu.SetDisplayVarXY', [40, 50, 42, 65504, 0]],
    ].map(([id, args]) => ({type: 'command', id, args: args.map(l)}));
    const browser = {};
    vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../resources/blocks/zmrobo-catalog.js'), 'utf8'), browser);
    for (const commands of [catalog, browser.ZM_CATALOG]) {
        const {source, unsupported} = generate(p(body), commands);
        assert.deepEqual(unsupported, []);
        for (const command of body) assert.ok(source.includes(command.id + '('), source);
    }
});
test('saved E7 button waits generate firmware-supported polling in both Blockly compilers', () => {
    const sceneCatalog = {};
    vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../resources/simulator3d/compiler/catalog-data.js'), 'utf8'), sceneCatalog);
    const sceneCompiler = require('../resources/simulator3d/compiler/core.js');
    const textCatalog = require('../resources/zmrobo/commands.json');
    const reference = require('../resources/blocks/zmrobo-robocode-reference.json');
    for (const [id, condition] of [
        ['rcu.WaitLeftButtonPressed', 'not rcu.GetLeftButton()'],
        ['rcu.WaitRightButtonPressed', 'not rcu.GetRightButton()'],
        ['rcu.WaitLeftButtonReleased', 'rcu.GetLeftButton()'],
        ['rcu.WaitRightButtonReleased', 'rcu.GetRightButton()']
    ]) {
        const command = {type:'command', id, args:[]};
        const replacement = `while ${condition}:\n    rcu.SetWaitForTime(0.01)`;
        for (const [compiler, commands] of [[generate, catalog], [sceneCompiler.generate, sceneCatalog.ZM_CATALOG]]) {
            const {source, unsupported} = compiler({...p([command]), controller:'E7', entry:'task1'}, commands);
            assert.ok(source.includes(replacement.split('\n').map(line => '    ' + line).join('\n')));
            assert.ok(!source.includes(id + '()'));
            assert.deepEqual(unsupported, []);
            for (const controller of ['E6', 'M6']) {
                assert.equal(compiler({...p([command]), controller}, commands).source, `import rcu\n\n\n${id}()\n`);
            }
        }
        assert.equal(textCatalog.find(command => command.id === id).controllerOverrides.E7.snippet, replacement);
        assert.ok(reference.blocks.some(block => block.id === 'rc_catalog_' + id.replace('.', '_') && block.call === id));
    }
});
test('removed H projects fail before migration, palette creation or code generation', () => {
    const controls = require('../resources/blocks/zmrobo-controls.js');
    const legacy = require('../resources/blocks/legacy/v1-blocks.js');
    for (const run of [() => generate({...p(), controller:'H'}, catalog),
        () => controls.defaultProject('H'), () => controls.toolbox('H'),
        () => controls.updatePorts(null, 'H'), () => controls.workspaceToProgram(null, 'H'),
        () => legacy.toolbox(catalog, 'H'), () => legacy.workspaceToProgram(null, catalog, 'H')])
        assert.throws(run, /H-RCU больше не поддерживается/);
    const sandbox = {};
    vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../resources/blocks/zmrobo-migrate.js'), 'utf8'), sandbox);
    assert.throws(() => sandbox.RoboMigrate({controller:'H'}, {}, []), /H-RCU больше не поддерживается/);
    for (const controller of ['E6','M6','E7'])
        assert.equal(controls.defaultProject(controller).controller, controller);
    const profiles = require('../runtime/zmrobo/simulator/catalog/hardware.json').controllers;
    assert.deepEqual(Object.keys(profiles).sort(), ['C6','E6','E7','M5','M6']);
    for (const [controller, motors, sensors] of [['E6',4,8],['M6',4,5],['E7',8,8]]) {
        assert.equal(profiles[controller].motorPorts, motors);
        assert.equal(profiles[controller].sensorPorts, sensors);
    }
    const r = spawnSync(process.env.PYTHON || 'python3', ['-B', '-c',
        'import sys\nsys.path.insert(0, sys.argv[1])\nfrom robot_worker import Robot\nfrom engine import World\nfor constructor in (Robot, World):\n    for metadata in ({"model":"H"}, {"controller":"H"}):\n        try: constructor(metadata)\n        except ValueError as error: assert "H-RCU" in str(error)\n        else: raise AssertionError("H worker accepted")\n',
        path.join(__dirname, '../runtime/zmrobo/simulator')], {encoding:'utf8', timeout:5000});
    assert.equal(r.status, 0, r.stderr);
});
test('3D Blockly validates saved E7 commands and preserves all eight motor ports', () => {
    const controls = require('../resources/simulator3d/compiler/reference-blocks.js');
    const reference = require('../resources/simulator3d/compiler/robocode-reference.json');
    const compiler = require('../resources/simulator3d/compiler/core.js');
    const bluetooth = catalog.find(command => command.id === 'rcu.SetBluetoothData');
    const uartCommand = {id:'fixture.SetUartDataE7', name:'rcu.SetUartData', label:'Отправить данные',
        sets:{E7:'Контроллер'}, args:[{label:'порт',value:7}, {label:'данные',value:255}, {label:'скорость',value:9600}]};
    const uartBlock = {id:'rc_fixture_uart', group:'rcu', controllers:['E7'], call:uartCommand.id,
        text:'Отправить по UART {P} данные {D} со скоростью {B}', order:['P','D','B'], output:null,
        args:[{name:'P',kind:'dropdown',value:7, options:[['P7',7],['P8',8]]},
            {name:'D', kind:'number', value:255}, {name:'B', kind:'number', value:9600}]};
    const fixtureCatalog = [...catalog.map(command => command === bluetooth ? {...command, sets:{E6:'Bluetooth'}} : command), uartCommand];
    const fixtureReference = {...reference, blocks:[...reference.blocks, uartBlock]};
    const noop = () => {};
    const definitions = new Map();
    const Blockly = {
        Blocks: new Proxy({}, {get: (blocks, type) => blocks[type] ||= {init:noop}}),
        Colours: {}, Css: {CONTENT: []}, Procedures: {}, FieldVariable: function () {}, FieldVariableGetter: function () {},
        defineBlocksWithJsonArray(rows) { for (const row of rows) definitions.set(row.type, row); },
        Xml: {domToWorkspace() { return definitions.get('rc_motor_port').args0[0].options(); }}
    };
    controls.register(Blockly, fixtureReference, fixtureCatalog);
    assert.match(controls.toolbox('E6'), /type="rc_bluetooth_send"/);
    assert.equal(definitions.get('rc_motor_port').args0[0].options().length, 4);
    assert.deepEqual(controls.loadXml({querySelectorAll: () => []}, {}).at(-1), ['M8', '8']);
    assert.doesNotMatch(controls.toolbox('E7'), /type="rc_bluetooth_send"/);
    const block = (type, inputs = {}, field = '') => ({id:type, type, getInputTargetBlock: name => inputs[name],
        getFieldValue: () => field, getNextBlock: () => null});
    const workspace = command => ({getAllVariables: () => [], getTopBlocks: () => [command]});
    assert.throws(() => controls.workspaceToProgram(workspace(block('rc_bluetooth_send')), 'E7'),
        error => error.blockId === 'rc_bluetooth_send' && /Команда недоступна для E7/.test(error.message));
    const motor = workspace(block('rc_motor_run', {M: block('rc_motor_port', {}, '8')}));
    assert.match(compiler.generate(controls.workspaceToProgram(motor, 'E7'), fixtureCatalog).source, /motor\.SetMotor\(8, 50\)/);
    assert.throws(() => controls.workspaceToProgram(motor, 'E6'), /Порт мотора.*от 1 до 4/);
    const alias = workspace(block('rc_electromagnet_power'));
    assert.match(compiler.generate(controls.workspaceToProgram(alias, 'E6'), fixtureCatalog).source,
        /actuator\.SetElectromagnet\(1, 100\)/);

    const controls2D = require('../resources/blocks/zmrobo-controls.js');
    const Field = function () {};
    Field.register = noop;
    controls2D.register({...Blockly, Field, FieldTextInput: Field}, fixtureReference, fixtureCatalog);
    const uart = port => workspace(block(uartBlock.id, {P:block('rc_sensor_port', {}, String(port))}));
    for (const [editor, generateCode] of [[controls2D, generate], [controls, compiler.generate]]) {
        editor.toolbox('E7');
        assert.match(generateCode(editor.workspaceToProgram(uart(8), 'E7'), fixtureCatalog).source,
            /rcu\.SetUartData\(8, 255, 9600\)/);
        assert.throws(() => editor.workspaceToProgram(uart(6), 'E7'),
            error => error.blockId === uartBlock.id && /порты P7, P8/.test(error.message));
    }
});
test('native bridge stamps queued and immediate messages with this document session', () => {
    const sent = [], events = [], handlers = {};
    const context = {URLSearchParams, location:{search:'?robomostSession=new-page'},
        document:{querySelectorAll:() => []},
        addEventListener:(name,fn) => {handlers[name]=fn;},
        dispatchEvent:event => events.push(event.detail),
        CustomEvent:class {constructor(name, options) {this.detail=options.detail;}},
        chrome:{webview:{addEventListener(){}, postMessage:message => sent.push(message)}}};
    vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../resources/blocks/native-bridge.js'), 'utf8'), context);
    context.RoboMostNative.send({type:'change',documentSession:'old-page'});
    handlers.error({message:'bootstrap'});
    assert.equal(sent.length, 2);
    assert.ok(sent.every(message => message.documentSession === 'new-page'));
    assert.ok(events.every(message => message.documentSession === 'new-page'));
    context.location.search = '?robomostSession=other-page';
    context.RoboMostNative.send({type:'state'});
    assert.equal(sent.at(-1).documentSession, 'new-page');
    const queued = []; let channelScript;
    const waiting = {...context, chrome:undefined, location:{search:'?robomostSession=queued-page'},
        qt:{webChannelTransport:{}},
        document:{...context.document, createElement:() => ({}), head:{appendChild:script => {channelScript=script;}}},
        QWebChannel:function(transport, ready) {ready({objects:{robomostBridge:{postMessage:message => queued.push(JSON.parse(message))}}});}};
    vm.runInNewContext(fs.readFileSync(path.join(__dirname, '../resources/blocks/native-bridge.js'), 'utf8'), waiting);
    waiting.RoboMostNative.send({type:'ready',documentSession:'stale-page'});
    assert.equal(queued.length, 0);
    channelScript.onload();
    assert.equal(queued.length, 1);
    assert.equal(queued[0].documentSession, 'queued-page');
});
function py(source, tail = '') {
    const r = spawnSync(process.env.PYTHON || 'python3', ['-c', source + '\n' + tail], { encoding: 'utf8', timeout: 5000 });
    assert.equal(r.status, 0, r.stderr || String(r.error));
    return r.stdout.replace(/\r\n/g, '\n');
}
function check(program, expected) { const r = generate(program, catalog); const text = py(r.source, 'import json; print(json.dumps({' + program.variables.map(v => JSON.stringify(v.name) + ':' + v.name).join(',') + '}))'); assert.deepEqual(JSON.parse(text), expected); return r; }
test('variables retain names, Unicode names and values; repeat evaluates count once', () => {
    const code = check(p([{ type: 'repeat', count: v('n'), body: [{ type: 'change', id: 'r', value: l(1) }, { type: 'set', id: 'n', value: l(0) }] }], [variable('n', 'count', 3), variable('r', 'результат')]), { count: 0, результат: 3 }).source;
    assert.doesNotMatch(code, /global /);
    assert.match(code, /результат \+= 1/);
});
test('nested loops and operator precedence', () => check(p([{ type: 'repeat', count: l(2), body: [{ type: 'repeat', count: l(3), body: [{ type: 'change', id: 'r', value: op(op(l(1), '+', l(2)), '*', l(4)) }] }] }], [variable('r', 'result')]), { result: 72 }));
test('if / else and until', () => check(p([{ type: 'until', condition: op(v('x'), '>=', l(3)), body: [{ type: 'change', id: 'x', value: l(1) }] }, { type: 'if', condition: op(v('x'), '==', l(3)), then: [], else: [{ type: 'set', id: 'x', value: l(-1) }] }], [variable('x', 'value')]), { value: 3 }));
test('inclusive ascending and descending loops preserve user counter', () => check(p([{ type: 'for', id: 'i', from: l(3), to: l(1), step: l(-1), body: [{ type: 'change', id: 's', value: v('i') }] }], [variable('i', 'index'), variable('s', 'total')]), { index: 1, total: 6 }));
test('lists, one-based indexing and string escaping', () => check(p([{ type: 'set', id: 'a', value: { type: 'list', items: [l('Привет\n"\\'), l(3)] } }, { type: 'append', list: v('a'), value: l(true) }, { type: 'setIndex', list: v('a'), index: l(2), value: l(7) }, { type: 'set', id: 'b', value: { type: 'index', list: v('a'), index: l(2) } }], [variable('a', 'items'), variable('b', 'value')]), { items: ['Привет\n"\\', 7, true], value: 7 }));
test('procedures use explicit args and declare only modified global variables', () => {
    const program = p([{ type: 'procedure', id: 'Add', args: [l(5)] }], [variable('x', 'total')], [{ id: 'Add', name: 'Add', args: [{ id: 'amount', name: 'amount' }], body: [{ type: 'change', id: 'x', value: v('amount') }] }]);
    const result = check(program, { total: 5 });
    assert.match(result.source, /def Add\(amount\):\n    global total/);
});
test('procedures with return values', () => check(p([{ type: 'set', id: 'x', value: { type: 'procedure', id: 'Double', args: [l(7)] } }], [variable('x', 'value')], [{ id: 'Double', name: 'Double', args: [{ id: 'a', name: 'number' }], body: [], result: op(v('a'), '*', l(2)) }]), { value: 14 }));
test('empty text join produces an empty string', () => check(p([{ type: 'set', id: 'x', value: { type: 'join', items: [] } }], [variable('x', 'text')]), { text: '' }));
test('trigonometry uses degrees', () => check(p([{ type: 'set', id: 'x', value: { type: 'builtin', name: 'round', args: [{ type: 'math', name: 'sin', value: l(90) }] } }], [variable('x', 'value')]), { value: 1 }));
test('invalid names and missing references fail explicitly', () => {
    for (const name of ['for', 'motor', 'int', 'bad name', '_zm_repeat_0', '1x'])
        assert.throws(() => generate(p([], [variable('x', name)]), catalog));
    assert.throws(() => generate(p([{ type: 'set', id: 'missing', value: l(0) }]), catalog));
    assert.throws(() => generate(p([], [variable('x', 'same'), variable('y', 'same')]), catalog));
});
test('all catalog calls generate syntactically valid Python and correct simulator flags', () => {
    const sources = [];
    for (const c of catalog) {
        const program = { ...p(), controller: Object.keys(c.sets)[0] };
        const call = { type: 'command', id: c.id, args: c.args.map(a => l(a.value)) };
        if (c.output) {
            program.variables = [variable('x', 'value')];
            program.body = [{ type: 'set', id: 'x', value: call }];
        }
        else
            program.body = [call];
        const r = generate(program, catalog);
        assert.equal(r.unsupported.includes(c.id), !c.sim);
        sources.push(r.source);
    }
    const r = spawnSync(process.env.PYTHON || 'python3', ['-c', 'import ast,json,sys\nfor source in json.load(sys.stdin): ast.parse(source)'], { input: JSON.stringify(sources), encoding: 'utf8', timeout: 5000 });
    assert.equal(r.status, 0, r.stderr);
    assert.equal(sources.length, catalog.length);
});
test('imports are unique and command arity is validated', () => {
    const call = { type: 'command', id: 'motor.SetMotor', args: [l(1), l(50)] };
    assert.equal((generate(p([call, call]), catalog).source.match(/import motor/g) || []).length, 1);
    assert.throws(() => generate(p([{ ...call, args: [] }]), catalog));
});
test('both camera APIs are available in 3D mode and remain hardware-only in 2D mode', () => {
    const cameras = catalog.filter(card => /^(ai|aicam)\./.test(card.id));
    assert.equal(cameras.length, 11);
    for (const camera of cameras) {
        const command = {type: 'command', id: camera.id, args: camera.args.map(arg => l(arg.value))};
        const program = {...p([command]), controller: Object.keys(camera.sets)[0]};
        const version2D = generate(program, catalog);
        const version3D = generate(program, catalog, {scene3D: true});
        assert.deepEqual(version2D.unsupported, [camera.id]);
        assert.deepEqual(version3D.unsupported, []);
        assert.equal(version2D.source, version3D.source);
        assert.match(version3D.source, new RegExp('^import ' + camera.id.split('.')[0] + '$', 'm'));
    }
});
test('native list operations preserve values and one-based indexing', () => {
    const program = p([{ type: 'append', list: v('a'), value: l(5) }, { type: 'append', list: v('a'), value: l(7) }, { type: 'listInsert', list: v('a'), index: l(2), value: l(6) }, { type: 'listReplace', list: v('a'), index: l('last'), value: l(8) }, { type: 'set', id: 'r', value: { type: 'listIndex', list: v('a'), value: l(6) } }, { type: 'listDelete', list: v('a'), index: l(1) }], [{ ...variable('a', 'items'), kind: 'list' }, variable('r', 'position')]);
    check(program, { items: [6, 8], position: 2 });
});
test('light threshold blocks generate a working comparison with the same hardware API', () => {
    const program = p([{ type: 'thresholdSet', kind: 'lightSetThreshold', port: l(1), value: l(50) }, { type: 'set', id: 'r', value: { type: 'threshold', kind: 'lightDigital', port: l(1) } }], [variable('r', 'detected')]);
    const r = generate(program, catalog);
    const prelude = 'import sys, types\nsensor=types.ModuleType("sensor")\nsensor.GetLightSensor=lambda port:25\nsensor.GetLightSensorData=lambda port:False\nsys.modules["sensor"]=sensor\n';
    py(prelude + r.source, 'assert detected is True');
    assert.deepEqual(r.unsupported, []);
});
test('RGB fields stay readable as hexadecimal Python constants', () => {
    const r = generate(p([{ type: 'command', id: 'sensor.SetSmartEyeMode', args: [l(1), l(9), { type: 'literal', value: 0xff0000, hex: true }] }]), catalog);
    assert.match(r.source, /0xFF0000/);
});
test('task1 shares assigned variables with custom functions and supports early returns',()=>{
    const program=p([{type:'set',id:'r',value:{type:'procedure',id:'Choose',args:[l(-8)]}},{type:'procedure',id:'Increase',args:[]}],[variable('r','result')],[
        {id:'Choose',name:'Choose',args:[{id:'x',name:'number'}],body:[{type:'if',condition:op(v('x'),'<',l(0)),then:[{type:'returnValue',value:{type:'builtin',name:'sgn',args:[v('x')]}}]},{type:'returnValue',value:l(10)}]},
        {id:'Increase',name:'Increase',args:[],body:[{type:'change',id:'r',value:l(3)}]}
    ]);program.entry='task1';
    const result=check(program,{result:2});assert.match(result.source,/def task1\(\):\n    global result/);assert.match(result.source,/\ntask1\(\)\n$/);
    assert.throws(()=>generate({...p([{type:'returnValue',value:l(0)}]),entry:'task1'},catalog),/внутри/);
    const sign=generate({...p([{type:'print',value:{type:'builtin',name:'sgn',args:[l(0)]}},{type:'print',value:{type:'builtin',name:'sgn',args:[l(4)]}}]),entry:'task1'},catalog);
    assert.equal(py(sign.source),'0\n1\n');
});

test('E7 command cards and blocks expose the verified controller signatures', () => {
    const zmSource = require('../resources/zmrobo/commands.json');
    const e7Variants = {
        'rcu.SetUartDataE7': ['rcu.SetUartData', 3],
        'rcu.GetUartDataE7': ['rcu.GetUartData', 2],
        'move.SetMotorPowerE7': ['move.SetMotorPower', 8],
        'rcu.SetMp3PlayE7': ['rcu.SetMp3Play', 1],
        'rcu.SetInSoundE7': ['rcu.SetInSound', 2],
        'sensor.GetLaserDistE7': ['sensor.GetLaserDist', 2],
    };
    const zmHelp = fs.readFileSync(path.join(__dirname, '..', 'resources/zmrobo/commands-info.html'), 'utf8');
    for (const [id, [name, arity]] of Object.entries(e7Variants)) {
        const text = zmSource.find(card => card.id === id);
        const legacy = zmSource.find(card => card.id === name);
        const block = catalog.find(card => card.id === id);
        assert.deepEqual(text.controllers, ['E7'], id);
        assert.ok(text.signature.startsWith(name + '('), id);
        assert.ok(zmHelp.includes(`id="${id}"`), id);
        assert.ok(legacy.controllers.includes('E6') && !legacy.controllers.includes('E7'), name);
        assert.equal(block.name, name);
        assert.equal(block.args.length, arity);
        const call = { type: 'command', id, args: block.args.map(arg => l(arg.value)) };
        const generated = generate({ ...p([call]), controller: 'E7' }, catalog).source;
        assert.ok(generated.includes(`${name}(${block.args.map(arg => JSON.stringify(arg.value)).join(', ')})`), id);
        assert.throws(() => generate({ ...p([{ ...call, id: name }]), controller: 'E7' }, catalog), /недоступна/);
    }
    for (const id of ['sensor.SetLightSensorThreshold', 'sensor.GetLightSensorThreshold', 'motor.SetMotorConstSpeedValue',
        'trace.SetTraceV2Threshold', 'sensor.GetComStrCompare', 'sensor.GetScanCamera']) {
        assert.deepEqual(zmSource.find(card => card.id === id)?.controllers, ['E7']);
        assert.ok(catalog.some(card => card.id === id && card.sets.E7));
        assert.ok(zmHelp.includes(`id="${id}"`));
    }
    assert.ok(catalog.filter(card => card.id.startsWith('iot.')).every(card => card.sets.E6 && !card.sets.E7));
});
