const assert = require('node:assert/strict');
const {spawnSync} = require('node:child_process');
const test = require('node:test');
const {generate} = require('../resources/blocks/ev3-diagram-generator.js');
const catalog = require('../resources/blocks/zmrobo-diagram-catalog.js');

function graph(nodes, edges, properties = {}) {
    return {...properties, nodes: nodes.map(([id, kind, fields = {}]) => ({id, kind, fields})),
        edges: edges.map(([from, to, output = 'next'], index) => ({id:'e' + index, from, to, output}))};
}

function project(main, controller = 'E6', functions = [], tasks = []) {
    return {format:'robomost-diagram', version:1, controller, platform:'zmrobo', language:'python', main, functions, tasks};
}

function compile(document, options) {
    const result = generate(document, options);
    assert.deepEqual(result.errors, []);
    assert.ok(result.code);
    return result;
}

function python(source) {
    const result = spawnSync(process.env.PYTHON || 'python3', ['-'], {input:source, encoding:'utf8', timeout:4000});
    if (result.error) throw result.error;
    assert.equal(result.status, 0, result.stderr);
}

const sdkStubs = `import sys, types, time
commands = []
rcu = types.ModuleType('rcu')
rcu.now = 0
rcu.GetSysTime = lambda: rcu.now
rcu.SetWaitForTime = lambda delay: commands.append(('wait', delay)) or time.sleep(delay)
rcu.SetSysTime = lambda: setattr(rcu, 'now', 0)
sys.modules['rcu'] = rcu
motor = types.ModuleType('motor')
motor.SetMotor = lambda port, speed: commands.append((port, speed))
motor.GetMotorCode = lambda port: port * 10
sys.modules['motor'] = motor
sensor = types.ModuleType('sensor')
sensor.GetLightSensor = lambda port: port * 35
sys.modules['sensor'] = sensor
`;

test('E7 wait blocks and command text poll controller buttons without legacy firmware calls', () => {
    const pressed = {commandId:'rcu.WaitLeftButtonPressed', args:[]};
    const released = {text:'rcu.WaitRightButtonReleased()'};
    const main = graph([
        ['start','start'], ['press','command',pressed], ['release','text',released], ['end','end']
    ], [['start','press'], ['press','release'], ['release','end']]);
    const {code,sourceMap} = compile(project(main, 'E7'));
    assert.match(code, /while not rcu\.GetLeftButton\(\):\n    rcu\.SetWaitForTime\(0\.01\)/);
    assert.match(code, /while rcu\.GetRightButton\(\):\n    rcu\.SetWaitForTime\(0\.01\)/);
    assert.doesNotMatch(code, /rcu\.Wait(?:Left|Right)Button/);
    assert.equal(sourceMap.filter(row => row.nodeId === 'release').length, 2);
    python(sdkStubs + `left = iter([0, 0, 1])
right = iter([1, 0])
rcu.GetLeftButton = lambda: next(left)
rcu.GetRightButton = lambda: next(right)
` + code + `assert commands == [('wait', 0.01)] * 3\n`);
    const e6 = compile(project(main, 'E6')).code;
    assert.match(e6, /rcu\.WaitLeftButtonPressed\(\)\nrcu\.WaitRightButtonReleased\(\)/);
    const task = {...main, id:'button-task', name:'WaitButtons'};
    const parallel = graph([['start','start'], ['end','end']], [['start','end']]);
    assert.match(compile(project(parallel, 'E7', [], [task])).code,
        /while not rcu\.GetLeftButton\(\):\n        _diagram_checkpoint\(\)\n        rcu\.SetWaitForTime\(0\.01\)/);
});

test('straight-line ZMROBO code omits the synthetic function and redundant globals', () => {
    const main = graph([
        ['start','start'], ['setup','text',{text:'speed = 50\nkP = rcu.GetSysTime() / 10'}],
        ['command','command',{commandId:'motor.SetMotor',args:['1','speed']}], ['end','end']
    ], [['start','setup'],['setup','command'],['command','end']]);
    const {code,sourceMap} = compile(project(main));
    assert.doesNotMatch(code, /global |def _diagram_main|speed = 0|kP = 0/);
    assert.match(code, /^speed = 50$/m);
    assert.ok(sourceMap.some(row=>row.nodeId==='setup' && row.sourceLine===2));
    python(sdkStubs + code + 'assert commands == [(1, 50)] and kP == 0\n');

    main.nodes[1].fields.text = 'speed = oldSpeed + 50\noldSpeed = 12';
    const withDefault = compile(project(main)).code;
    assert.match(withDefault, /^oldSpeed = 0$/m);
    python(sdkStubs + withDefault + 'assert commands == [(1, 50)] and oldSpeed == 12\n');
});

test('native Python in a diagram runs loops, calls routines and preserves pasted indentation and strings', () => {
    const nativeText = [
        '\tmessage = """a', ' b', '\tc"""',
        '\tdef weight(value):', '\t    return Scale(value)',
        '\ttotal = 0', '\tfor i in range(4):', '\t    if i % 2:',
        '\t        total += weight(i)', '\twhile total < 12:', '\t    total += 1'
    ].join('\r\n');
    const routine = graph([
        ['start','start'], ['finish','return',{value:'value * 2'}]
    ], [['start','finish']], {id:'scale',name:'Scale',parameters:[{name:'value',type:'Number'}],returnType:'Number'});
    const main = graph([
        ['start','start'], ['native','text',{mode:'native',text:nativeText}],
        ['decision','if',{condition:'total == 12 && weight(1) == 2'}],
        ['pass','text',{text:'print(message)'}], ['fail','text',{text:'print("unexpected")'}],
        ['end','end']
    ], [
        ['start','native'], ['native','decision'], ['decision','pass','yes'], ['decision','fail','no'],
        ['pass','end'], ['fail','end']
    ]);
    for (const controller of ['E6','M6','E7']) {
        const {code,sourceMap} = compile(project(main, controller, [routine]));
        assert.ok(sourceMap.some(row=>row.nodeId==='native' && row.sourceLine===2));
        python('printed = []\nprint = printed.append\n' + code + 'assert printed == ["a\\n b\\n\\tc"]\n');
    }
});

test('a disconnected draft does not block a ZMROBO diagram, while connected text still gets checked', () => {
    const main = graph([
        ['start','start'], ['run','text',{text:'print(5)'}], ['end','end'],
        ['draft','text',{text:'draft = ('}], ['draftLoop','while',{condition:'?'}],
        ['draftNative','text',{mode:'native',text:'if syntax error'}]
    ], [
        ['start','run'], ['run','end'], ['draft','draftLoop'], ['draftLoop','draftNative','body']
    ]);
    const result = compile(project(main));
    assert.deepEqual(result.diagnostics, []);
    assert.doesNotMatch(result.code, /draft|syntax error/);
    main.edges[0].to = 'draft';
    main.edges[2].to = 'run';
    const active = generate(project(main));
    assert.ok(active.errors.some(report => report.nodeId === 'draft'));
});

test('all ZMROBO palette commands generate compilable Python on each available controller', () => {
    const all = [];
    for (const controller of ['E6','M6','E7']) {
        const {commands} = catalog.forController(controller);
        assert.ok(commands.length > 100);
        const task = graph([['start','start'],['end','end']], [['start','end']], {id:'worker',name:'worker'});
        for (const command of commands) {
            const taskAction = ['startTask','stopTask','waitTask','taskRunning'].includes(command.id);
            const fields = {commandId:command.id, ...(taskAction ? {args:['worker']} : {})};
            const main = graph([['start','start'],['op','command',fields],['end','end']], [['start','op'],['op','end']]);
            const result = compile(project(main, controller, [], taskAction ? [task] : []));
            assert.ok(result.commands.includes(command.id));
            if (!taskAction) {
                const emitted = command.buttonWait ? 'while ' + command.buttonWait + ':' : command.function + '(';
                assert.ok(result.code.includes(emitted), command.id);
            }
            all.push([command.id,result.code]);
        }
    }
    python(`for name, source in ${JSON.stringify(all)}:\n    compile(source, name, 'exec')\n`);
});

test('diagram arguments honor the explicit accessory ports in the controller catalogue', () => {
    const camera = catalog.forController('E7').byId['aicam.SetAICamCmd'];
    assert.equal(camera.args[0].restrictPorts, true);
    assert.deepEqual(camera.args[0].options, [['7', 'P7'], ['8', 'P8']]);
    const main = graph([
        ['start','start'], ['camera','command',{commandId:camera.id,args:['P8','"camera"']}], ['end','end']
    ], [['start','camera'],['camera','end']]);
    assert.match(compile(project(main, 'E7')).code, /aicam\.SetAICamCmd\(8, "camera"\)/);
    main.nodes[1].fields.args[0] = '6';
    assert.ok(generate(project(main, 'E7')).errors.some(error =>
        error.nodeId === 'camera' && /порты P7, P8/.test(error.message)));
    main.nodes[1] = {id:'camera',kind:'command',fields:{commandId:'sensor.GetLightSensor',args:['P5']}};
    assert.match(compile(project(main, 'M6')).code, /sensor\.GetLightSensor\(5\)/);
});

test('ZMROBO diagram combines modules and global/local state with explicit wait units', () => {
    const functionGraph = graph([
        ['start','start'], ['calculate','text',{text:'local = correction + 1\nspeed += local'}], ['return','return',{value:'local'}]
    ], [['start','calculate'],['calculate','return']], {id:'calc', name:'adjust', returnType:'Number', parameters:[{name:'correction',type:'Number'}]});
    const main = graph([
        ['start','start'],
        ['data','text',{text:'speed = sensor1\nvalues[4] = {1,2,3}\nvalues[3] = encoder2\nrcu.SetWaitForTime(0.001)'}],
        ['call','call',{functionId:'calc',args:['values[3]'],result:'answer'}],
        ['wait','command',{commandId:'rcu.SetWaitForTime',args:['1']}],
        ['run','command',{commandId:'motor.SetMotor',args:['LEFT','speed']}],
        ['end','end']
    ], [['start','data'],['data','call'],['call','wait'],['wait','run'],['run','end']]);
    const document = project(main,'M6',[functionGraph]);
    document.portNames = {motorNames:{1:'LEFT'}};
    const {code,sourceMap} = compile(document,{robot:{sensors:[{port:1,type:'light'}]}});
    assert.match(code, /sensor\.GetLightSensor\(1\)/);
    assert.match(code, /motor\.GetMotorCode\(2\)/);
    assert.match(code, /LEFT = 1/);
    assert.ok(sourceMap.some(item=>item.nodeId==='data'&&item.sourceLine===3));
    python(sdkStubs + code + 'assert speed == 56 and answer == 21 and commands == [("wait", 0.001), ("wait", 0.001), (1, 56)]\n');
});

test('ordinary loops and exclusive counted loops preserve repeatable control flow', () => {
    const main = graph([
        ['start','start'], ['init','text',{text:'total = 0\ni = 99\nrounds = 0'}],
        ['loop','for',{counter:'i',start:'1',end:'4',step:'1'}], ['add','text',{text:'total += i'}],
        ['begin','text',{text:'rounds += 1'}], ['again','if',{condition:'rounds < 3'}], ['end','end']
    ], [
        ['start','init'], ['init','loop'], ['loop','add','body'], ['add','loop'], ['loop','begin','exit'],
        ['begin','again'], ['again','begin','yes'], ['again','end','no']
    ]);
    const {code} = compile(project(main));
    assert.match(code, /while True:/);
    assert.match(code, /for .* in _diagram_range\(1, 4, 1\):/);
    python(code + 'assert total == 6 and i == 99 and rounds == 3\n');
});

test('parallel diagram branches run concurrently and join before reading results', () => {
    const main = graph([
        ['start','start'],['init','text',{text:'left = 0\nright = 0'}],['split','parallel',{branches:2}],
        ['left','text',{text:'left = 11'}],['right','text',{text:'right = 22'}],['join','joinTasks'],
        ['finish','text',{text:'answer = left + right'}],['end','end']
    ], [
        ['start','init'],['init','split'],['split','left','task:0'],['split','right','task:1'],
        ['left','join'],['right','join'],['join','finish'],['finish','end']
    ]);
    const {code} = compile(project(main));
    assert.match(code, /import _thread/);
    python(sdkStubs + code + 'assert answer == 33\n');
});

test('saved named tasks can be started and joined', () => {
    const task = graph([['start','start'],['add','text',{text:'done += 1'}],['end','end']],
        [['start','add'],['add','end']], {id:'9609a45c-638e-4e38-b4aa-bb3787b99a87',name:'worker'});
    const main = graph([
        ['start','start'],['init','text',{text:'done = 0'}],
        ['run','command',{commandId:'startTask',args:[task.id]}],
        ['wait','text',{text:'waitTask(worker)'}],['end','end']
    ], [['start','init'],['init','run'],['run','wait'],['wait','end']]);
    const {code} = compile(project(main,'E7',[],[task]));
    python(sdkStubs + code + 'assert done == 1\n');
});

test('validation retains unsupported-command warnings and source locations', () => {
    const commands = catalog.forController('M6').commands;
    const command = commands.find(item=>!item.sim);
    const main = graph([
        ['start','start'], ['command','command',{commandId:command.id}], ['end','end']
    ], [['start','command'],['command','end']]);
    assert.match(compile(project(main,'M6')).warnings[0].message,/2D/);
    const bad = graph([['start','start'],['text','text',{text:'x = 1\nmotor.NotACommand(1)'}],['end','end']],
        [['start','text'],['text','end']]);
    const {firstDiagnostic} = generate(project(bad));
    assert.equal(firstDiagnostic.nodeId,'text');
    assert.equal(firstDiagnostic.line,2);
});
