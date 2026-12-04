'use strict';
const assert = require('node:assert/strict');
const {spawn} = require('node:child_process');
const {mkdir, mkdtemp, readFile, rm, writeFile} = require('node:fs/promises');
const {tmpdir} = require('node:os');
const path = require('node:path');
const {createInterface} = require('node:readline');
const {test} = require('node:test');
const {runInNewContext} = require('node:vm');

const app = path.resolve(__dirname, '..');
const media = path.join(app, 'resources', 'simulator3d');
const script = path.join(app, 'runtime', 'zmrobo3d', 'desktop-host.cjs');

async function createHost(t, {autoReply = true, sceneCall = () => null} = {}) {
    const storage = await mkdtemp(path.join(tmpdir(), 'robomost-scene-editor-'));
    const host = spawn(process.execPath, [script, media, storage, 'python3']);
    const projects = new Map(), buffers = new Map(), outputs = [];
    const entries = {openFile: '', saveFile: '', opened: [], sketches: [], compiled: [], adopted: new Map()};
    const send = message => host.stdin.write(JSON.stringify(message) + '\n');
    let notify;
    const changed = () => new Promise(resolve => { notify = resolve; });
    createInterface({input: host.stdout}).on('line', line => {
        const message = JSON.parse(line);
        outputs.push(message);
        if (message.type === 'request') {
            const {id, action, data} = message;
            let result = null;
            if (action === 'saveFile' || action === 'openFile') result = entries[action];
            if (action === 'adoptProgramFile') result = entries.adopted.get(data.path) ?? data.path;
            if (action === 'openEditor') { entries.opened.push(data); result = true; }
            if (action === 'editArduinoSketch') { entries.sketches.push(data); result = true; }
            if (action === 'editorBuffer') result = buffers.get(data.path) ?? null;
            if (action === 'projectWorkingDirectory') result = entries.projectWorkingDirectory ?? null;
            if (action === 'blocksBuffer') result = {project: projects.get(data.path) ?? null};
            if (action === 'compileBlocks') {
                entries.compiled.push(data.project);
                result = {source: 'print("saved from blocks")', unsupported: []};
            }
            if (action === 'buildEv3ForScene') result = {error: 'native test fixture'};
            send({type: 'response', id, result});
        } else if (autoReply && message.message?.kind === 'call') {
            const {id, robotId, op, args} = message.message;
            const reply = {kind: 'reply', id, robotId};
            try {
                reply.result = sceneCall(robotId, op, args);
            } catch (error) {
                reply.error = error.message;
            }
            send({type: 'scene', message: reply});
        }
        notify?.();
    });
    t.after(async () => {
        host.stdin.end();
        if (host.exitCode === null) await new Promise(resolve => host.once('exit', resolve));
        await rm(storage, {recursive: true, force: true});
    });
    async function waitFor(predicate, offset = 0) {
        for (;;) {
            const value = outputs.slice(offset).find(predicate);
            if (value) return value;
            await changed();
        }
    }
    await waitFor(event => event.type === 'ready');
    return {storage, buffers, projects, entries, outputs, waitFor,
        scene(message) { const offset = outputs.length; send({type: 'scene', message}); return offset; }};
}

test('3D transfer binds only the matching robot placed from its original gallery', async () => {
    const source = await readFile(path.join(media, 'app.js'), 'utf8');
    const section = (start, end) => {
        const from = source.indexOf(`  ${start}`), to = source.indexOf(`  ${end}`, from + 1);
        assert(from >= 0 && to > from);
        return source.slice(from, to);
    };
    const results = [], choices = [], errors = [];
    const original = {id: 'robot-1', name: 'Existing robot', options: {controller: 'M6'}, program: {assigned: true}};
    const slots = [original];
    const addButton = {disabled: false};
    let hooks, finishPlacement;
    const context = {
        assets: null, bench: {robotLibrary: []}, slots, activeIndex: 0, aquaMode: false,
        ready: true, running: false, starting: false, manual: false, fieldUpdating: false, aquaSession: null,
        $: () => addButton, fullOptions: value => value, controllerError: () => '',
        robotChoices: () => [{id: 'e6', controller: 'E6'}, {id: 'ev3', controller: 'EV3'}],
        createRobotGallery(options) {
            hooks = options;
            return {open(entries) { choices.push(entries); }, close() { options.onClose(); }};
        },
        changeRoster(options) {
            context.ready = false;
            return new Promise(resolve => {
                finishPlacement = success => {
                    context.ready = true;
                    if (!success) {
                        resolve(false);
                        return;
                    }
                    const added = {id: `robot-${slots.length + 1}`, name: 'New robot', options};
                    slots.push(added);
                    resolve(added);
                };
            });
        },
        updateProgram(message) { slots.find(slot => slot.id === message.robotId).program = message; },
        vscode: {postMessage: message => results.push(message)},
        syncPrograms() {}, status() {}, fail2: error => errors.push(error.message), robotTitle: options => options.controller
    };
    runInNewContext([
        section('var matchingProgramOffer', '$("addRobot").onclick'),
        section('function sceneBusy()', 'function projectOptionsInSection'),
        section('function bindDesktopProgram', 'function replica')
    ].join('\n'), context);
    const offer = requestId => ({kind: 'desktopOfferMatchingRobot', requestId,
        controller: 'E6', path: `/project/${requestId}.rmdiagram`, name: `${requestId}.rmdiagram`});

    context.desktopProgramAction(offer(1));
    assert.deepEqual(choices[0].map(entry => entry.id), ['e6']);
    await assert.rejects(hooks.onAdd({controller: 'EV3'}), /E6/);
    const failed = hooks.onAdd({controller: 'E6'});
    finishPlacement(false);
    assert.equal(await failed, false);
    assert.equal(results.length, 0);

    const first = hooks.onAdd({controller: 'E6'});
    context.desktopProgramAction({kind: 'desktopCompatibleRobots', requestId: 2, controller: 'E6'});
    assert.equal(results.at(-1).busy, true);
    context.desktopProgramAction({kind: 'desktopCancelProgramOffer', requestId: 1});
    finishPlacement(true);
    await first;
    assert.equal(results.at(-1).requestId, 1);
    assert.equal(results.at(-1).name, undefined);
    assert.equal(slots[1].program, undefined);

    context.desktopProgramAction(offer(3));
    const next = hooks.onAdd({controller: 'E6'});
    finishPlacement(true);
    assert.equal(await next, true);
    hooks.onClose();
    assert.equal(results.at(-1).requestId, 3);
    assert.equal(results.at(-1).name, 'New robot');
    assert.equal(slots[2].program.reference.path, '/project/3.rmdiagram');
    assert.equal(slots[1].program, undefined);
    assert.deepEqual(original.program, {assigned: true});

    context.desktopProgramAction(offer(4));
    hooks.onClose();
    const ordinary = hooks.onAdd({controller: 'EV3'});
    finishPlacement(true);
    await ordinary;
    assert.equal(results.at(-1).requestId, 4);
    assert.equal(results.at(-1).name, undefined);
    assert.equal(slots[3].program, undefined);
    assert.deepEqual(errors, []);
});

test('create and open from 3D bind the program before opening its controller-aware editor', {timeout: 15000}, async t => {
    const h = await createHost(t);
    const ready = h.scene({kind: 'ready', robotId: 'robot-1', programs: {}});
    await h.waitFor(message => message.message?.kind === 'program', ready);
    h.entries.saveFile = path.join(h.storage, 'Новая');
    let offset = h.scene({kind: 'createProgram', controller: 'E6', robotId: 'robot-2', water: true});
    const first = await h.waitFor(message => message.action === 'openEditor', offset);
    const file = h.entries.saveFile + '.py';
    assert.deepEqual(first.data, {path: file, controller: 'E6', robotId: 'robot-2', water: true});
    assert.equal(await readFile(file, 'utf8'), 'import rcu\n\ndef task1():\n    pass\n\ntask1()\n');
    const binding = h.outputs.slice(offset).find(m => m.message?.kind === 'program');
    assert.equal(binding.message.reference.path, file);
    assert.equal(binding.message.robotId, 'robot-2');
    assert(h.outputs.indexOf(binding) < h.outputs.indexOf(first));

    h.entries.openFile = path.join(h.storage, 'Main.cpp');
    await writeFile(h.entries.openFile, 'int main() {}');
    offset = h.scene({kind: 'chooseProgram', controller: 'EV3', robotId: 'robot-1', water: true});
    assert.deepEqual((await h.waitFor(m => m.action === 'openEditor', offset)).data,
        {path: h.entries.openFile, controller: 'EV3', robotId: 'robot-1', water: true});
    offset = h.scene({kind: 'openProgram', controller: 'E6', robotId: 'robot-2', water: true});
    assert.equal((await h.waitFor(m => m.action === 'openEditor', offset)).data.path, file);

    h.entries.openFile = path.join(h.storage, 'Sketch.ino');
    await writeFile(h.entries.openFile, 'void setup() {}\nvoid loop() {}\n');
    const pins = {line0: 'A1'};
    offset = h.scene({kind: 'chooseProgram', controller: 'UNO', robotId: 'robot-3', pins, water: true});
    assert.deepEqual((await h.waitFor(m => m.action === 'editArduinoSketch', offset)).data,
        {path: h.entries.openFile, pins, water: true, robotId: 'robot-3'});
    assert.equal(h.outputs.filter(m => m.message?.kind === 'error').length, 0);
});

test('native ZMROBO blocks open for editing and compile the current editor buffer when needed', {timeout: 15000}, async t => {
    const h = await createHost(t);
    const file = h.entries.openFile = path.join(h.storage, 'Курс.zmblocks');
    const project = {format: 'robomost-blocks', platform: 'zmrobo', language: 'python', version: 1,
        controller: 'E7', workspace: {xml: '<xml/>'}};
    await writeFile(file, JSON.stringify(project));
    const offset = h.scene({kind: 'chooseProgram', controller: 'E7', robotId: 'robot-1'});
    assert.deepEqual((await h.waitFor(m => m.action === 'openEditor', offset)).data,
        {path: file, controller: 'E7', robotId: 'robot-1', water: false});
    assert.equal(h.entries.compiled.length, 0);

    const unsaved = {...project, workspace: {xml: '<xml><block type="rc_start"/></xml>'}};
    h.projects.set(file, unsaved);
    h.entries.saveFile = path.join(h.storage, 'Field.zm3d');
    const saving = h.scene({kind: 'save3dProject', options: {profile: 'e7', controller: 'E7'}, cells: {}});
    assert.deepEqual((await h.waitFor(m => m.action === 'compileBlocks', saving)).data.project,
        {...unsaved, format: 'zmrobo-blocks'});
    await h.waitFor(m => m.action === 'saveFile', saving);
    assert.equal(JSON.parse(await readFile(file, 'utf8')).workspace.xml, '<xml/>');
    assert.equal(h.outputs.filter(m => m.message?.kind === 'error').length, 0);
});

function withGraphText(project, text) {
    const start = project.main.nodes[0], end = project.main.nodes.at(-1);
    return {...project, main:{
        nodes:[start, {id:'read',kind:'text',fields:{text}}, end],
        edges:[{id:'a',from:start.id,to:'read',output:'next'},{id:'b',from:'read',to:end.id,output:'next'}]
    }};
}

test('3D creates and runs an edited ZMROBO diagram with the selected robot ports', {timeout: 15000}, async t => {
    const h = await createHost(t, {sceneCall: (id, op) => op === 'read' ? 41 : null});
    const devices = {1:{kind:'light'}};
    for (const controller of ['E6', 'M6', 'E7']) {
        const file = h.entries.saveFile = path.join(h.storage, controller + '.rmdiagram');
        const create = h.scene({kind:'createProgram', controller, robotId:'robot-1', devices});
        const open = await h.waitFor(m => m.action === 'openEditor', create);
        assert.deepEqual(open.data, {path:file, controller, robotId:'robot-1', water:false,
            robot:{controller, platform:'zmrobo', sensors:[{port:1,type:'light'}]}});
        const initial = JSON.parse(await readFile(file,'utf8'));
        assert.equal(initial.format,'robomost-diagram');
        assert.equal(initial.language,'python');
        assert.equal(initial.controller,controller);
        const live = withGraphText(initial, 'motor.SetMotor(1, sensor1)\nprint("live ' + controller + '")');
        h.projects.set(file,live);
        const options = {profile:controller==='E7'?'e7':'robot1', controller, ports:[1,3], sensorPorts:[1,2], devices};
        const run = h.scene({kind:'run', options, cells:{}});
        const event = await h.waitFor(m => ['finished','error'].includes(m.message?.kind),run);
        assert.equal(event.message.kind,'finished',event.message.text);
        const calls = sceneResults(h,run,'call');
        assert(calls.some(({op,args}) => op === 'motor' && args[0] === 1 && args[1] === 41));
        assert.equal(sceneResults(h,run,'log').map(value=>value.text).join('').trim(),'live ' + controller);
        assert.deepEqual(JSON.parse(await readFile(file,'utf8')),initial);

        if (controller === 'E6') {
            h.entries.saveFile = path.join(h.storage, 'Field.zm3d');
            const save = h.scene({kind:'save3dProject', options, cells:{}});
            await h.waitFor(m => m.action === 'saveFile', save);
            let bytes;
            for (let attempt=0; attempt < 100 && !bytes; ++attempt) {
                bytes=await readFile(h.entries.saveFile,'utf8').catch(()=>null);
                if (!bytes) await new Promise(resolve=>setTimeout(resolve,10));
            }
            const data = JSON.parse(bytes);
            assert.equal(data.program.kind,'diagram');
            assert.equal(data.program.name,'E6.rmdiagram');
            assert.deepEqual(data.program.project,live);
            assert.match(data.program.source,/motor\.SetMotor\(1, sensor\.GetLightSensor\(1\)\)/);
        }
    }
});

test('3D keeps reflected-light defaults on land and passes EV3 program sensor modes to the native builder', {timeout: 15000}, async t => {
    const h=await createHost(t);
    const file=h.entries.openFile=path.join(h.storage,'line.rmdiagram');
    const template=JSON.parse(await readFile(path.join(app,'resources/examples/diagrams/move-and-limit.rmdiagram'),'utf8'));
    const diagram={...withGraphText(template,'reading = sensor1\nWatch("value", reading)'),functions:[]};
    await writeFile(file,JSON.stringify(diagram));
    const devices={1:{kind:'color'},2:{kind:'sonar',mode:'distanceInches'}};
    const open=h.scene({kind:'chooseProgram',controller:'EV3',robotId:'robot-1',devices});
    const land=[{port:1,type:'color',mode:'reflected'},{port:2,type:'ultrasonic',mode:'distanceInches'}];
    assert.deepEqual((await h.waitFor(event=>event.action==='openEditor',open)).data.robot.sensors,land);
    const options={controller:'EV3',ports:[2,3],devices};
    const run=h.scene({kind:'run', robotId:'robot-1', options});
    const request=await h.waitFor(event=>event.action==='buildEv3ForScene',run);
    assert.deepEqual(request.data.sensors,land);
    assert.match(request.data.code,/GetColorReflected\(S1\)/);
    await h.waitFor(event=>event.message?.kind==='error',run);

    h.projects.set(file,{...diagram,initialSensorModes:{1:'ambient'}});
    const withSavedMode=h.scene({kind:'run',robotId:'robot-1',options});
    const overridden=await h.waitFor(event=>event.action==='buildEv3ForScene',withSavedMode);
    assert.deepEqual(overridden.data.initialSensorModes,{1:'ambient'});
    assert.match(overridden.data.code,/GetColorAmbient\(S1\)/);
});

test('3D passes both water EV3 paddle motors and both manipulator motors to the native builder', {timeout: 15000}, async t => {
    const h = await createHost(t);
    const file = h.entries.openFile = path.join(h.storage, 'cargo.cpp');
    await writeFile(file, 'int main() { SetMotorPower(A, 50); return 0; }\n');
    const open = h.scene({kind: 'chooseProgram', controller: 'EV3', robotId: 'robot-1', water: true, devices: {}});
    await h.waitFor(event => event.action === 'openEditor', open);
    const run = h.scene({kind: 'run', options: {controller: 'EV3', water: true, ports: [2, 3], motorPorts: [2, 3, 1, 4], devices: {}}});
    const request = await h.waitFor(event => event.action === 'buildEv3ForScene', run);
    assert.equal(request.data.water, true);
    assert.deepEqual(request.data.ports, [2, 3, 1, 4]);
});

test('3D runs the adopted project path with fresh editor and disk contents', {timeout: 15000}, async t => {
    const h = await createHost(t);
    const picked = h.entries.openFile = path.join(h.storage, 'external.py');
    const file = path.join(h.storage, 'project.py');
    await writeFile(picked, 'print("external file")\n');
    await writeFile(file, 'print("project file")\n');
    h.entries.adopted.set(picked, file);
    h.buffers.set(file, 'print("editor version")\n');

    const offset = h.scene({kind: 'chooseProgram', controller: 'E6', robotId: 'robot-1'});
    assert.equal((await h.waitFor(m => m.action === 'openEditor', offset)).data.path, file);
    const binding = h.outputs.slice(offset).find(m => m.message?.kind === 'program').message;
    assert.equal(binding.reference.path, file);

    // Use the same binding exchange as an assignment made from the desktop editor.
    h.scene({kind: 'syncPrograms', robotId: 'robot-1', programs: {
        'robot-1': {reference: {path: file}, assigned: true}
    }});
    const run = {kind: 'run', options: {controller: 'E6', ports: [1, 3], sensorPorts: [1, 2]}, cells: {}};
    async function outputOfRun() {
        const start = h.scene(run);
        await h.waitFor(message => message.message?.kind === 'finished', start);
        const events = h.outputs.slice(start);
        assert.equal(events.filter(message => message.message?.kind === 'error').length, 0);
        return events.filter(message => message.message?.kind === 'log')
            .map(message => message.message.text).join('').trim();
    }
    assert.equal(await outputOfRun(), 'editor version');
    h.buffers.delete(file);
    await writeFile(file, 'print("saved version")\n');
    assert.equal(await outputOfRun(), 'saved version');
});

test('3D Python shares relative files at project root between separate runs', {timeout: 15000}, async t => {
    const h = await createHost(t);
    h.entries.projectWorkingDirectory = h.storage;
    const programs = path.join(h.storage, 'Программы');
    await mkdir(programs);
    const writer = path.join(programs, 'Write.py');
    const reader = path.join(programs, 'Read.py');
    await writeFile(writer, 'with open("measurements.txt", "w", encoding="utf-8", newline="") as file:\n    file.write("10\\n")\n');
    await writeFile(reader, 'with open("measurements.txt", "a", encoding="utf-8", newline="") as file:\n    file.write("20\\n")\nwith open("measurements.txt", encoding="utf-8") as file:\n    print(file.read(), end="")\n');

    h.scene({kind: 'syncPrograms', robotId: 'robot-1', programs: {
        'robot-1': {reference: {path: writer}, assigned: true},
        'robot-2': {reference: {path: reader}, assigned: true}
    }});
    const options = {controller: 'E6', ports: [1, 3], sensorPorts: [1, 2]};
    let start = h.scene({kind: 'run', options, cells: {}});
    await h.waitFor(message => message.message?.kind === 'finished', start);
    assert.equal(await readFile(path.join(h.storage, 'measurements.txt'), 'utf8'), '10\n');

    start = h.scene({kind: 'run', robots: [{id: 'robot-2', options, cells: {}}]});
    await h.waitFor(message => message.message?.kind === 'finished', start);
    assert.equal(sceneResults(h, start, 'log').map(message => message.text).join(''), '10\n20\n');
    assert.equal(await readFile(path.join(h.storage, 'measurements.txt'), 'utf8'), '10\n20\n');
    await assert.rejects(readFile(path.join(programs, 'measurements.txt')), {code: 'ENOENT'});
});

test('3D scene clocks keep short waits in simulated time and recover browser timer delays', async () => {
    const source = await readFile(path.join(media, 'app.js'), 'utf8');
    const clockModule = source.slice(source.indexOf('  // src/scene-clock.js'), source.indexOf('  // src/rock-geometry.js'));
    const clockFactory = runInNewContext(clockModule + '\nsceneClock');
    let wall = 0, physicsTime = 0;
    const clock = clockFactory({ids: ['robot-1'], now: () => wall,
        step: seconds => { physicsTime += seconds; wall += 0.4; },
        delay: async ms => { wall += Math.max(4, ms); }});
    async function wait(ms) {
        await clock.advance('robot-1', ms / 1000);
        wall += 0.55;
    }
    for (let iteration = 1; iteration <= 1000; ++iteration) {
        await wait(3);
        await wait(3);
        await wait(1);
        if (iteration % 50 === 0) {
            await wait(3);
            await wait(3);
        }
    }
    assert(Math.abs(clock.time - 7.12) < 1e-8);
    assert(Math.abs(physicsTime - 7.12) < 1e-8);
    assert(Math.abs(wall - 7120) < 8, `Wall time ${wall} ms`);

    const shared = clockFactory({ids: ['left', 'right'], now: () => 0,
        step() {}, delay: async () => {}});
    const left = shared.advance('left', 0.007);
    assert.equal(shared.time, 0);
    await shared.advance('right', 0.003);
    assert.equal(shared.time, 0.003);
    await Promise.all([left, shared.advance('right', 0.004)]);
    assert.equal(shared.time, 0.007);
});

test('3D runs a single Klann walker and relays motor commands to its joints', {timeout: 15000}, async t => {
    const h = await createHost(t);
    const file = path.join(h.storage, 'klann.py');
    await writeFile(file, 'import rcu\nimport motor\nspeed = 30\n' +
        'motor.SetMotor(1, speed)\nmotor.SetMotor(3, speed)\nrcu.SetWaitForTime(1)\n' +
        'motor.SetMotorStop(1)\nmotor.SetMotorStop(3)\n');
    h.scene({kind: 'syncPrograms', robotId: 'robot-1', programs: {
        'robot-1': {reference: {path: file}, assigned: true}
    }});

    const start = h.scene({kind: 'run', cells: {}, options: {
        controller: 'E6', drive: 'articulated', ports: [], sensorPorts: [1, 2]
    }});
    const {message} = await h.waitFor(event => ['finished', 'error'].includes(event.message?.kind), start);
    assert.equal(message.kind, 'finished', message.text);
    const calls = h.outputs.slice(start).map(event => event.message)
        .filter(event => event?.kind === 'call' && ['motor', 'advance'].includes(event.op));
    assert.deepEqual(calls.slice(0, 5).map(call => [call.op, ...call.args]),
        [['motor', 1, 30], ['motor', 3, 30], ['advance', 1], ['motor', 1, 0], ['motor', 3, 0]]);
});

function cameraProgramOptions(controller, devices = {}) {
    return {controller, ports: [1, 3], sensorPorts: [1, 2], devices};
}

function sceneResults(host, offset, kind) {
    return host.outputs.slice(offset).map(event => event.message).filter(event => event?.kind === kind);
}

async function bindPython(host, programs) {
    const bindings = {};
    for (const [robotId, source] of Object.entries(programs)) {
        const file = path.join(host.storage, `${robotId}.py`);
        await writeFile(file, source);
        bindings[robotId] = {reference: {path: file}, assigned: true};
    }
    host.scene({kind: 'syncPrograms', robotId: 'robot-1', programs: bindings});
    const offset = host.scene({kind: 'selectRobot', robotId: 'robot-1'});
    await host.waitFor(event => event.message?.kind === 'program', offset);
}

test('3D Python preserves memory presets and reads and writes cell 156', {timeout: 15000}, async t => {
    const cells = new Map([[128, -12.5], [156, 17.25]]);
    const h = await createHost(t, {sceneCall: (_robotId, op, args) => {
        if (op === 'motor') return null;
        const [register, address, value] = args;
        assert.equal(register, 'cells');
        if (op === 'set') {
            cells.set(address, value);
            return null;
        }
        assert.equal(op, 'get_default');
        return cells.get(address) ?? value;
    }});
    await bindPython(h, {'robot-1': 'import rcu\nassert rcu.GetData(128) == -12.5\n'
        + 'assert rcu.GetData(156) == 17.25\nrcu.SetData(156, 31.5)\nassert rcu.GetData(156) == 31.5\n'
        + 'try:\n    rcu.GetData(157)\nexcept ValueError:\n    print("capacity verified")\n'});
    const start = h.scene({kind: 'run', options: cameraProgramOptions('E6'), cells: Object.fromEntries(cells)});
    await h.waitFor(event => event.message?.kind === 'finished', start);
    assert.deepEqual(sceneResults(h, start, 'error'), []);
    assert.equal(sceneResults(h, start, 'log').map(message => message.text).join('').trim(), 'capacity verified');
    assert.equal(cells.get(156), 31.5);
});

test('3D Python relays legacy and E7 camera calls to their own robots', {timeout: 15000}, async t => {
    const h = await createHost(t, {autoReply: false});
    await bindPython(h, {
        'robot-1': 'import ai\nai.SetAICamData(3, 1)\nai.SetWaitForAICamData(3, 1)\nai.SetAICamLED(1)\n'
            + 'print("legacy", ai.GetAICamData(2), ai.GetAICamVoice(4))\n',
        'robot-2': 'import aicam\naicam.SetAICamCmd(7, "road")\naicam.SetWaitAICamCmd(7, "road")\n'
            + 'print("modern", aicam.GetAICam(7, 2, 4), aicam.GetAICamStr(7, 1), '
            + 'aicam.GetAICamIDData(8, 9, 4), aicam.GetAICamIDStr(8, 9))\n',
    });
    const offset = h.scene({kind: 'run', robots: [
        {id: 'robot-1', cells: {}, options: cameraProgramOptions('E6', {2: {kind: 'camera'}})},
        {id: 'robot-2', cells: {}, options: cameraProgramOptions('E7', {7: {kind: 'camera'}, 8: {kind: 'camera'}})},
    ]});
    const state = new Map([['robot-1', {time: 0, calls: []}], ['robot-2', {time: 0, calls: []}]]);
    const handled = new Set();
    const initial = [];
    for (const robotId of state.keys())
        initial.push(await h.waitFor(event => event.message?.kind === 'call' && event.message.robotId === robotId, offset));
    assert.notEqual(initial[0].message.id, initial[1].message.id);
    h.scene({kind: 'reply', robotId: 'robot-2', id: initial[0].message.id, error: 'wrong robot'});

    for (;;) {
        const {message} = await h.waitFor(event => event.message?.kind === 'finished'
            || event.message?.kind === 'call' && !handled.has(event.message.id), offset);
        if (message.kind === 'finished') break;
        const {id, robotId, op, args} = message;
        handled.add(id);
        const participant = state.get(robotId);
        assert(participant);
        let result = null;
        if (op === 'advance') {
            participant.time += args[0];
        } else if (op === 'device') {
            assert.equal(args[0], 'vision');
            const [action, ...parameters] = args.slice(1);
            participant.calls.push([action, ...parameters]);
            if (action.endsWith('_ready')) result = participant.time >= .02;
            if (action === 'legacy_read') result = 217;
            if (action === 'legacy_voice') result = 1;
            if (action === 'modern_read') result = parameters[0] === 7 ? 42 : 18;
            if (action === 'modern_text') result = parameters[0] === 7 ? 'линия' : 'код';
        } else assert.equal(op, 'motor');
        h.scene({kind: 'reply', id, robotId, result});
    }

    assert.deepEqual(state.get('robot-1').calls, [
        ['legacy_mode', null, 3, 1], ['legacy_mode', null, 3, 1],
        ['legacy_ready', null], ['legacy_ready', null], ['legacy_led', null, 1],
        ['legacy_read', null, 2], ['legacy_voice', null, 4],
    ]);
    assert.deepEqual(state.get('robot-2').calls, [
        ['modern_mode', 7, 'road'], ['modern_mode', 7, 'road'], ['modern_ready', 7], ['modern_ready', 7],
        ['modern_read', 7, 2, 4, false], ['modern_text', 7, 1, false],
        ['modern_read', 8, 9, 4, true], ['modern_text', 8, 9, true],
    ]);
    const logs = sceneResults(h, offset, 'log');
    assert.equal(logs.filter(m => m.robotId === 'robot-1').map(m => m.text).join('').trim(), 'legacy 217 1');
    assert.equal(logs.filter(m => m.robotId === 'robot-2').map(m => m.text).join('').trim(), 'modern 42 линия 18 код');
    assert.deepEqual(sceneResults(h, offset, 'error'), []);
});

test('3D Python camera APIs return empty data when the robot has no camera', {timeout: 15000}, async t => {
    const h = await createHost(t);
    await bindPython(h, {'robot-1': 'import ai, aicam\nai.SetWaitForAICamData(1)\naicam.SetWaitAICamCmd(7, "road")\n'
        + 'print(ai.GetAICamData(1), ai.GetAICamVoice(1), aicam.GetAICam(7, 1, 2), repr(aicam.GetAICamStr(7, 1)), '
        + 'aicam.GetAICamIDData(7, 1, 2), repr(aicam.GetAICamIDStr(7, 1)))\n'});
    const offset = h.scene({kind: 'run', options: cameraProgramOptions('E7'), cells: {}});
    await h.waitFor(event => event.message?.kind === 'finished', offset);
    assert(sceneResults(h, offset, 'call').every(call => call.op === 'motor'));
    assert.deepEqual(sceneResults(h, offset, 'error'), []);
    assert.equal(sceneResults(h, offset, 'log').map(m => m.text).join('').trim(), "0 0 0 '' 0 ''");
});

test('3D discards a delayed camera reply after stopping and launching a different worker', {timeout: 15000}, async t => {
    const h = await createHost(t, {autoReply: false});
    await bindPython(h, {'robot-1': 'import aicam\naicam.SetAICamCmd(7, "color")\nprint("new run")\n'});
    const robot = {id: 'robot-1', cells: {}, options: cameraProgramOptions('E7', {7: {kind: 'camera'}})};
    const old = h.scene({kind: 'run', robots: [robot]});
    const beforeStop = (await h.waitFor(event => event.message?.kind === 'call', old)).message;
    const stop = h.scene({kind: 'stop'});
    await h.waitFor(event => event.message?.kind === 'stopped', stop);
    const newer = h.scene({kind: 'run', options: robot.options, cells: {}});
    const afterStop = (await h.waitFor(event => event.message?.kind === 'call', newer)).message;
    assert(afterStop.id > beforeStop.id);
    h.scene({kind: 'reply', id: beforeStop.id, robotId: beforeStop.robotId, error: 'old run'});
    h.scene({kind: 'reply', id: afterStop.id, result: null});
    let handled = afterStop.id;
    for (;;) {
        const {message} = await h.waitFor(event => event.message?.kind === 'finished'
            || event.message?.kind === 'call' && event.message.id > handled, newer);
        if (message.kind === 'finished') break;
        handled = message.id;
        assert.equal(message.op, 'motor');
        h.scene({kind: 'reply', id: handled, result: null});
    }
    assert.deepEqual(sceneResults(h, newer, 'error'), []);
    assert.equal(sceneResults(h, newer, 'log').map(m => m.text).join('').trim(), 'new run');
});

test('3D Python camera programs read physical QR targets from the simulator', {timeout: 15000}, async t => {
    const {Physics, PROFILES} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
    const robots = [
        {id: 'robot-1', profile: 'camera-e6-forward', qr: '174'},
        {id: 'robot-2', profile: 'camera-e7-1756-forward', qr: 'Старт'},
    ].map(spec => {
        const robot = new Physics({...PROFILES[spec.profile], profile: spec.profile});
        robot.setStart(0, 0, 0);
        robot.addObject({id: 'qr', kind: 'wall', x: .42, z: 0, size: [.11, .11, .004], mass: 0,
            color: '#fafafa', heading: -Math.PI / 2, vision: {type: 'qrcode', value: spec.qr, flat: false}});
        return {...spec, robot};
    });
    const h = await createHost(t, {sceneCall: (id, op, args) => robots.find(r => r.id === id).robot.call(op, args)});
    await bindPython(h, {
        'robot-1': 'import ai\nai.SetWaitForAICamData(3, 0)\nprint(ai.GetAICamData(1))\n',
        'robot-2': 'import aicam\naicam.SetWaitAICamCmd(7, "qrcode")\nprint(aicam.GetAICamStr(7, 1))\n',
    });
    const offset = h.scene({kind: 'run', robots: robots.map(({id, robot}) => ({id, cells: {}, options: robot.options}))});
    await h.waitFor(event => event.message?.kind === 'finished', offset);
    assert.deepEqual(sceneResults(h, offset, 'error'), []);
    const logs = sceneResults(h, offset, 'log');
    for (const {id, qr, robot} of robots) {
        assert(robot.world.time >= .12);
        assert.equal(logs.filter(m => m.robotId === id).map(m => m.text).join('').trim(), qr);
    }
});
