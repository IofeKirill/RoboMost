'use strict';

const fs = require('node:fs');
const path = require('node:path');
const readline = require('node:readline');
const {packAssets, unpackAssets} = require('./simulator3d/project-assets.js');
const {diagram:validDiagram,vexBlocks:validVexBlocks} = require('./simulator/portable.js');

const [media, storage, pythonCommand, importedProgramsDirectory = path.join(storage, 'imports')] = process.argv.slice(2);
const requestLimit = 64 * 1024 * 1024;
const maxAssetSize = 40_000_000;
const commands = new Map();
const callbacks = new Map();
const listeners = new Set();
const viewListeners = new Set();
const disposeListeners = new Set();
let serial = 0;
let initialized = false;

function send(message) {
    process.stdout.write(JSON.stringify(message) + '\n');
}

function request(action, data) {
    return new Promise((resolve, reject) => {
        const id = ++serial;
        callbacks.set(id, {resolve, reject});
        send({type: 'request', id, action, data});
    });
}

const ev3Sensors = new Map([
    ['sonar', ['ultrasonic', ['distanceCm', 'distanceInches', 'singleCm', 'singleInches', 'listen']]],
    ['gyro', ['gyro', ['angle', 'rate', 'angleAndRate']]],
    ['color', ['color', ['reflected', 'ambient', 'color', 'reflectedRaw', 'rgbRaw']]],
    ['touch', ['touch', ['touch', 'bump']]],
    ['ir', ['ir', ['proximity', 'seeker', 'remote', 'remoteAdvanced']]],
    ['light', ['nxt_light', ['reflected', 'ambient']]],
    ['compass', ['compass', ['heading']]],
    ['irSeeker', ['irseeker', ['dc', 'ac']]]
]);

function sceneRobot(controller, devices, water) {
    const ev3 = controller === 'EV3';
    const limit = ev3 ? 4 : controller === 'M6' ? 5 : 8;
    const sensors = Object.entries(devices || {}).flatMap(([key, device]) => {
        const port = Number(key);
        if (!Number.isInteger(port) || port < 1 || port > limit || typeof device?.kind !== 'string') return [];
        if (!ev3) return [{port, type:device.kind}];
        const spec = ev3Sensors.get(device.kind);
        if (!spec) return [];
        const [type, modes] = spec;
        const mode = modes.includes(device.mode) ? device.mode :
            water && type === 'color' ? 'color' : modes[0];
        const channel = Number(device.settings?.channel ?? device.channel);
        const settings = type === 'ir' && Number.isInteger(channel) && channel >= 1 && channel <= 4 ? {channel} : undefined;
        return [{port,type,mode,...(settings ? {settings} : {})}];
    });
    return {controller, platform:ev3 ? 'ev3' : 'zmrobo', sensors};
}

async function programDevices(file) {
    try {
        if ((await fs.promises.stat(file)).size > 2 * 1024 * 1024) return undefined;
        const source = await fs.promises.readFile(file, 'utf8');
        if (/\.(?:rmdiagram|zmblocks)$/i.test(file)) return JSON.parse(source).deviceConfiguration;
        const record = source.match(/^(?:#|\/\/) RoboMost devices: (\{[^\r\n]*\})[ \t]*\r?$/m);
        return record ? JSON.parse(record[1]) : undefined;
    } catch {
        return undefined;
    }
}

async function diagramBuffer(file, controller, signal) {
    const buffer = await request('blocksBuffer', {path:file});
    signal?.throwIfAborted();
    if (buffer?.error) throw Error(buffer.error);
    const project = buffer?.project ?? JSON.parse(await fs.promises.readFile(file, 'utf8'));
    signal?.throwIfAborted();
    if (!validDiagram(project) || project.controller !== controller)
        throw Error('Выбери блок-схему для ' + controller + '.');
    return project;
}

async function vexVisualProject(file, controller, signal) {
    if (/\.rmdiagram$/i.test(file)) return diagramBuffer(file, controller, signal);
    const buffer = await request('blocksBuffer', {path:file});
    signal?.throwIfAborted();
    if (buffer?.error) throw Error(buffer.error);
    const project = buffer?.project ?? JSON.parse(await fs.promises.readFile(file, 'utf8'));
    if (!validVexBlocks(project) || project.controller !== controller)
        throw Error('Выбери программу из блоков для ' + controller + '.');
    return project;
}

async function compileVexVisual(file, controller, robotId, signal) {
    const project = await vexVisualProject(file, controller, signal);
    let source;
    if (validVexBlocks(project)) {
        const result = await request('compileVexBlocks', {project,robotId});
        if (result?.error) throw Error(result.error);
        source = result?.source;
    } else {
        const robot = await request('vexRobotConfiguration', {robotId});
        if (robot?.controller !== controller) throw Error('Выбери робота ' + controller + '.');
        source = generateDiagram(project, robot);
    }
    signal?.throwIfAborted();
    if (typeof source !== 'string' || !source.trim()) throw Error('В программе VEX IQ нет исполняемых блоков.');
    return {project,source,filename:file};
}

function generateDiagram(project, robot) {
    const generator = require(path.resolve(media, '../blocks/ev3-diagram-generator.js'));
    const result = generator.generate(project, {robot, scene3D:true});
    if (result.errors.length) throw Error(result.errors.slice(0,12).map(error=>error.message).join('\n'));
    if (project.platform === 'zmrobo') {
        const catalog = require(path.resolve(media, '../blocks/zmrobo-diagram-catalog.js')).forController(project.controller);
        const unsupported = result.commands.map(id=>catalog.byId[id]).filter(command=>command && !(command.sim3d ?? command.sim));
        if (unsupported.length) throw Error('В 3D-модели недоступны: ' + unsupported.map(command=>command.title).join(', '));
    }
    return result.code;
}

function subscribe(list, handler) {
    list.add(handler);
    return {dispose: () => list.delete(handler)};
}

function readStored(name) {
    try {
        const file = path.join(storage, name);
        if (fs.statSync(file).size <= requestLimit)
            return JSON.parse(fs.readFileSync(file, 'utf8'));
    } catch {}
    return {};
}

function writeStored(name, data) {
    fs.mkdirSync(storage, {recursive: true});
    const file = path.join(storage, name);
    fs.writeFileSync(file + '.tmp', JSON.stringify(data));
    fs.renameSync(file + '.tmp', file);
}

const settings = readStored('settings.json');
function sceneLibrary(state) {
    if (!Array.isArray(state?.robotLibrary)) return {robotLibrary: []};
    return packAssets(unpackAssets({robotLibrary: state.robotLibrary, robotAssets: state.robotAssets}));
}
let robotLibrary = readStored('robot-library.json');
if (!Array.isArray(robotLibrary.robotLibrary)) {
    try {
        robotLibrary = sceneLibrary(readStored('session.json'));
    } catch {
        robotLibrary = {robotLibrary: []};
    }
}
let savedLibrary = JSON.stringify(robotLibrary);
const uri = fsPath => ({fsPath, scheme: 'file'});
const panel = {
    active: true,
    visible: true,
    reveal() {},
    dispose() { for (const listener of disposeListeners) listener(); },
    onDidDispose: handler => subscribe(disposeListeners, handler),
    onDidChangeViewState: handler => subscribe(viewListeners, handler),
    webview: {
        postMessage: message => send({type: 'scene', message}),
        onDidReceiveMessage: handler => subscribe(listeners, handler),
        asWebviewUri: value => value.fsPath,
        cspSource: 'file:'
    }
};

const vscode = {
    Uri: {file: uri, joinPath: (base, ...parts) => uri(path.join(base.fsPath, ...parts))},
    ViewColumn: {Active: 1},
    workspace: {
        isTrusted: true,
        workspaceFolders: [{uri: uri(storage)}],
        getConfiguration: () => ({get() {}}),
        fs: {
            stat: file => fs.promises.stat(file.fsPath),
            readFile: file => fs.promises.readFile(file.fsPath),
            writeFile: (file, bytes) => fs.promises.writeFile(file.fsPath, bytes)
        },
        async openTextDocument(file) {
            const source = await request('editorBuffer', {path: file.fsPath});
            return {file, isDirty: typeof source === 'string', getText: () => source};
        }
    },
    window: {
        createWebviewPanel: () => panel,
        async showOpenDialog(options) {
            const selected = await request('openFile', options);
            return selected ? [uri(selected)] : undefined;
        },
        async showSaveDialog(options) {
            const selected = await request('saveFile', options);
            return selected ? uri(selected) : undefined;
        },
        async showInputBox(options) {
            const {title, prompt, value} = options;
            return (await request('input', {title, prompt, value})) ?? undefined;
        },
        showTextDocument: doc => request('openEditor', {path: doc.file.fsPath})
    },
    commands: {
        registerCommand(name, handler) {
            commands.set(name, handler);
            return {dispose: () => commands.delete(name)};
        },
        async executeCommand(name, file) {
            if (name === 'zmroboBlocks.compileFile') {
                const buffer = await request('blocksBuffer', {path: file.fsPath});
                if (buffer?.error) throw Error(buffer.error);
                const source = buffer?.project ?? JSON.parse(await fs.promises.readFile(file.fsPath, 'utf8'));
                const project = source?.format === 'robomost-blocks' && source.platform === 'zmrobo'
                    ? {...source, format: 'zmrobo-blocks'} : source;
                const result = await request('compileBlocks', {project});
                return {...result, project, controller: project.controller,
                    filename: file.fsPath.replace(/\.zmblocks$/i, '.py')};
            }
            if (name === 'vscode.openWith')
                return request('openEditor', {path: file.fsPath});
        }
    }
};

const fullscreen = {
    beginSidebar: () => () => {},
    watchSidebar: () => ({dispose() {}}),
    syncSidebar() {},
    owns: () => false,
    async set(current, enabled) {
        const actual = await request('fullscreen', {enabled});
        current.webview.postMessage({kind: 'fullscreenStatus', enabled: actual});
    }
};

const context = {
    extensionPath: __dirname,
    subscriptions: [],
    globalState: {
        get: (key, fallback) => settings[key] ?? fallback,
        update(key, value) {
            const next = {...settings, [key]: value};
            writeStored('settings.json', next);
            settings[key] = value;
        }
    }
};

function asset(name) {
    if (typeof name !== 'string' || !/^[\w./-]+\.(?:json|glb|fbx|png|svg)$/i.test(name))
        throw Error('Некорректный путь 3D-ресурса.');
    const filename = fs.realpathSync(path.resolve(media, name));
    const relative = path.relative(fs.realpathSync(media), filename);
    if (!relative || relative.startsWith('..') || path.isAbsolute(relative) ||
        fs.statSync(filename).size > maxAssetSize)
        throw Error('Не удалось открыть 3D-ресурс.');
    return fs.readFileSync(filename).toString('base64');
}

async function dispatch(message) {
    if (message.type === 'response') {
        const callback = callbacks.get(message.id);
        if (callback) {
            callbacks.delete(message.id);
            if (message.error) callback.reject(Error(message.error));
            else callback.resolve(message.result);
        }
    } else if (message.type === 'visibility') {
        panel.visible = panel.active = message.visible;
        for (const listener of viewListeners) listener();
    } else if (message.type === 'state') {
        const library = sceneLibrary(message.state);
        const serialized = JSON.stringify(library);
        if (serialized !== savedLibrary) {
            writeStored('robot-library.json', library);
            robotLibrary = library;
            savedLibrary = serialized;
        }
    } else if (message.type === 'asset') {
        try {
            send({type: 'asset', id: message.id, data: asset(message.name)});
        } catch (error) {
            send({type: 'asset', id: message.id, error: error.message});
        }
    } else if (message.type === 'boot') {
        send({type: 'boot', state: robotLibrary});
    } else if (message.type === 'scene' && initialized) {
        for (const listener of listeners) await listener(message.message);
    }
}

fs.mkdirSync(storage, {recursive: true});
require('./simulator3d/extension.js').activate(context, vscode, {fullscreen, python: pythonCommand,
    importedProgramsDirectory,
    pythonWorkingDirectory: () => request('projectWorkingDirectory'),
    programDevices,
    vexVisualProject,
    compileVexVisual,
    openProgram:(file,controller,robotId,water,devices)=>request('openEditor',{path:file,controller,robotId,water,
        ...(path.extname(file).toLowerCase()==='.rmdiagram'?{robot:sceneRobot(controller,devices,water)}:{})}),
    adoptProgram:(file)=>request('adoptProgramFile',{path:file}),
    async compileZmDiagram(file,controller,options) {
        const project = await diagramBuffer(file,controller);
        const devices = options?.devices ?? require('./simulator3d/media/physics.cjs').PROFILES[options?.profile]?.devices;
        const source = generateDiagram(project,sceneRobot(controller,devices,options?.water));
        return {kind:'diagram',project,source,filename:file.replace(/\.rmdiagram$/i,'.py')};
    },
    arduino:{appRoot:path.resolve(__dirname,'../..'),storage,editorBuffer:file=>request('editorBuffer',{path:file}),
    async resolveSketch(file) {
        const result=await request('resolveArduinoSketch',{path:file});
        if(!result?.source)throw Error(result?.error||'Не удалось открыть скетч Arduino.');
        return result.source;
    },
    editSketch:(file,pins,water,robotId)=>request('editArduinoSketch',{path:file,pins,water,robotId})},
    ev3:{async build(file,options,signal) {
        const controller=options.controller||'EV3';
        if (controller==='IQ1'||controller==='IQ2') {
            const data={path:file,water:false,controller,robotId:options.robotId};
            if (/\.(?:rmdiagram|zmblocks)$/i.test(file)) {
                const {project,source}=await compileVexVisual(file,controller,options.robotId,signal);
                if (project.codeLanguage==='python') throw Error('Выбери C++ для этой сборки.');
                data.code=source;
            }
            signal.throwIfAborted();
            return request('buildEv3ForScene',data);
        }
        const water=options.water===true;
        const robot=sceneRobot('EV3',options.devices,water);
        const data={path:file,water,ports:options.motorPorts??options.ports,
            motorTypes:options.nativeMotorTypes,devices:options.devices,sensors:robot.sensors};
        if(path.extname(file).toLowerCase()==='.rmdiagram'){
            const project=await diagramBuffer(file,'EV3',signal);
            data.code=generateDiagram(project,robot);
            data.initialSensorModes=project.initialSensorModes;
        }
        signal.throwIfAborted();
        return request('buildEv3ForScene',data);
    },
         cancelBuild:()=>request('cancelEv3Build',{})}});

// The upstream reads its HTML when creating the panel. RoboMost already loads
// the equivalent local document through its embedded browser.
commands.get('zmrobo3d.open')().then(() => {
    initialized = true;
    send({type: 'ready'});
}).catch(error => {
    send({type: 'fatal', text: error.message});
    process.exitCode = 1;
    process.stdin.destroy();
});

readline.createInterface({input: process.stdin}).on('line', line => {
    if (line.length > requestLimit) return;
    Promise.resolve().then(() => dispatch(JSON.parse(line))).catch(error => {
        send({type: 'scene', message: {kind: 'error', text: error.message}});
    });
}).on('close', () => {
    panel.dispose();
    for (const subscription of context.subscriptions) subscription.dispose();
});
