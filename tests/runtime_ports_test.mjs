// Actual C++ runtime TCP integration for the EV3, NXT and SPIKE profiles.
import {createServer} from 'node:net';
import {spawn, spawnSync} from 'node:child_process';
import {mkdtempSync, writeFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join, dirname, resolve, basename} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const work = mkdtempSync(join(tmpdir(), 'robomost-shared-ports-'));
const compiler = process.env.CXX || 'g++', windows = process.platform === 'win32';
let server;
const sockets = new Set(), sessions = new Map();
const sources = ['tests/runtime_ports_sample.cpp', 'runtime/runtime.cpp', 'runtime/launcher.cpp',
  'runtime/screen.cpp', 'runtime/screen_api.cpp', 'runtime/extra_api.cpp', 'runtime/device_config.cpp', 'runtime/sensor_api.cpp'];
function build(binary, brick = false) {
  const files = (brick ? sources.filter(s => !s.endsWith('/launcher.cpp')) : sources).map(s => join(root, s));
  const flags = /^cl(?:\.exe)?$/i.test(basename(compiler))
    ? ['/nologo', '/std:c++17', '/EHsc', '/utf-8', '/I'+join(root, 'runtime'), '/Fe:'+binary, '/Fo:'+work+'/',
      ...(brick ? ['/DEV3STUDIO_BRICK=1'] : []), ...files, 'ws2_32.lib']
    : ['-std=c++17', '-pthread', '-Wall', '-Wextra', '-I'+join(root, 'runtime'),
      ...(brick ? ['-DEV3STUDIO_BRICK=1'] : []), ...files, '-o', binary, ...(windows ? ['-lws2_32'] : [])];
  const result = spawnSync(compiler, flags, {cwd: work, encoding: 'utf8'});
  assert.equal(result.status, 0, result.error?.message || result.stderr || result.stdout);
}
async function run(binary, controller, motors, sensors) {
  const config = join(work, controller+'.txt');
  writeFileSync(config, `controller=${controller}\nmotor.${String.fromCharCode(64+motors)}.brake=0\n`);
  const child = spawn(binary, [], {cwd:work, env:{...process.env, EV3STUDIO_HOST:'127.0.0.1',
    EV3STUDIO_PORT:String(server.address().port), EV3STUDIO_TOKEN:'ports', EV3STUDIO_ROBOT:String(motors),
    EV3STUDIO_CONFIG:config}});
  let output = '';
  child.stdout.on('data', data => output += data); child.stderr.on('data', data => output += data);
  const code = await new Promise((done,reject) => {
    const timeout = setTimeout(() => { child.kill(); reject(Error('Port fixture timed out')); }, 15000);
    child.once('error', reject); child.once('close', code => {clearTimeout(timeout); done(code);});
  });
  assert.equal(code, 0, output); assert.match(output, new RegExp(`PORT_PROFILE_OK ${motors} ${sensors}`));
  return sessions.get(String(motors));
}
try {
  const binary = join(work, windows ? 'ports.exe' : 'ports'); build(binary);
  server = createServer(socket => {
    sockets.add(socket); socket.once('close', () => sockets.delete(socket));
    let pending = '', rows, clock = 0;
    socket.on('data', data => {
      pending += data;
      for (;;) {
        const end = pending.indexOf('\n'); if (end < 0) break;
        const line = pending.slice(0,end).replace(/\r$/, ''); pending = pending.slice(end+1);
        const [operation,...args] = line.split('\t').map(decodeURIComponent);
        if (operation === 'HELLO') { assert.equal(args[0], 'ports'); rows=[];sessions.set(args[1], rows);socket.write('OK\n');continue; }
        rows.push([operation, ...args]);
        const value = operation === 'encoder' ? '123' : operation === 'color_rgb_raw' ? '10,20,30,0'
          : operation === 'sensor_values' ? '1,2' : operation === 'motor_busy' ? '0'
          : operation === 'time' ? String(++clock) : '';
        socket.write('OK\t'+encodeURIComponent(value)+'\n');
      }
    });
  });
  await new Promise(done => server.listen(0, '127.0.0.1', done));
  for (const [controller,motors,sensors] of [['EV3',4,4], ['NXT',3,4], ['SPIKE',6,6]]) {
    const rows = await run(binary, controller, motors, sensors);
    const last = String.fromCharCode(64+motors);
    assert(rows.some(row => row[0]==='motor_target' && row[1]===last), `${controller} last motor extra API`);
    assert(rows.some(row => row[0]==='motor_stop' && row[1]===last && row[2]==='0'), `${controller} last-port brake`);
    assert(rows.some(row => row[0]==='sensor_values' && row[1]===String(sensors)), `${controller} last generic sensor port`);
    if (controller === 'EV3') {
      const pair = rows.findIndex(row => row[0] === 'motor_speed_percent' && row[1] === 'B' && row[2] === '25');
      const commands = rows.slice(pair, pair + 12);
      assert.deepEqual(commands, [
        ['motor_speed_percent','B','25'], ['motor_speed_percent','C','25'],
        ['time'], ['time'],
        ['motor_stop','B','0'], ['motor_stop','C','0'],
        ['motor_degrees','B','40','90','1'], ['motor_degrees','C','40','90','1'],
        ['motor_busy','B'], ['motor_busy','C'], ['motor_stop','B','1'], ['motor_stop','C','1']
      ], 'EV3 motor pair starts and stops both ports, then waits for both angle commands');
      const group = rows.findIndex(row => row[0] === 'motor_speed_percent' && row[1] === 'A' && row[2] === '26');
      const all = ['A', 'B', 'C', 'D'];
      const subset = ['A', 'C', 'D'];
      const operations = [
        ...all.map(port => ['motor_speed_percent', port, '26']), ['time'], ['time'],
        ...all.map(port => ['motor_stop', port, '1']),
        ...all.map(port => ['motor_degrees', port, '45', '180', '1']),
        ...all.map(port => ['motor_busy', port]),
        ...subset.map(port => ['motor', port, '42']),
        ...subset.map(port => ['motor_speed_percent', port, '43']),
        ...subset.map(port => ['motor_stop', port, port === 'D' ? '0' : '1'])
      ];
      assert.deepEqual(rows.slice(group, group + operations.length), operations,
        'EV3 three and four motor commands share their waits and honor individual brake settings');
    }
    for (const row of rows) {
      if (/^(?:motor|encoder)/.test(row[0])) assert(row[1]>='A' && row[1]<=last, `${controller} invalid motor reached TCP: ${row}`);
      if (/^(?:sensor|color)/.test(row[0])) assert(Number(row[1])>=1 && Number(row[1])<=sensors, `${controller} invalid sensor reached TCP: ${row}`);
    }
    assert.deepEqual(rows.slice(-motors), Array.from({length:motors}, (_,p) => ['motor_stop',String.fromCharCode(65+p),p===motors-1?'0':'1']), `${controller} launcher stops exactly its outputs`);
  }
  // A desktop machine can execute the stock-API guard with a mocked hardware
  // transport. A SPIKE project setting must never enlarge physical EV3 arrays.
  if (!windows) {
    const guard = join(work, 'brick-guard'); build(guard, true);
    writeFileSync(join(work, 'brick.txt'), 'controller=SPIKE\nmotor.D.brake=0\n');
    const result = spawnSync(guard, [], {cwd:work, encoding:'utf8', env:{...process.env, EV3STUDIO_CONFIG:join(work,'brick.txt')}});
    assert.equal(result.status, 0, result.stderr || result.stdout);
    assert.match(result.stdout, /PORT_PROFILE_OK 4 4/);
  }
  console.log('Port profiles: EV3 4/4, NXT 3/4, SPIKE 6/6, E/F and IN5/IN6, calibration/brakes, TCP rejection and physical EV3 guard passed');
} finally {
  for (const socket of sockets) socket.destroy();
  if (server) await new Promise(done => server.close(done));
  rmSync(work,{recursive:true,force:true});
}
