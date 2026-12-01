// C++ API integration fixture. No npm packages or physical EV3 are required.
import { createServer } from 'node:net';
import { spawnSync, spawn } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname, resolve, basename } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const work = mkdtempSync(join(tmpdir(), 'ev3-sensor-api-'));
const exe = join(work, process.platform === 'win32' ? 'program.exe' : 'program');
const compiler = process.env.CXX || 'g++';
let server;
const sockets = new Set();
try {
  const sources = [join(root, 'tests/sensor_api_sample.cpp'),
    join(root, 'runtime/runtime.cpp'), join(root, 'runtime/launcher.cpp'), ...['screen.cpp','screen_api.cpp','extra_api.cpp','device_config.cpp','sensor_api.cpp'].map(file=>join(root,'runtime',file))];
  const compilerArgs = /^cl(?:\.exe)?$/i.test(basename(compiler))
    ? ['/nologo', '/std:c++17', '/EHsc', '/utf-8', '/I' + join(root, 'runtime'),
      '/Fe:' + exe, '/Fo:' + work + '/', ...sources, 'ws2_32.lib']
    : ['-std=c++17', '-pthread', '-Wall', '-Wextra', '-I' + join(root, 'runtime'),
      ...sources, '-o', exe, ...(process.platform === 'win32' ? ['-lws2_32'] : [])];
  // Keep MSVC object/PDB output inside the disposable directory as well.
  const build = spawnSync(compiler, compilerArgs, { encoding: 'utf8', cwd: work });
  assert.equal(build.status, 0, build.error?.message || build.stderr || build.stdout);

  // Non-round raw values and a separate background catch loss of raw channels.
  const rawSamples = [
    [73, 211, 509, 37],
    [1020, 0, 0, 17], [0, 1020, 0, 22], [0, 0, 1020, 29], [1020, 0, 1020, 31],
    [100, 200, 300, 99], [900, 1000, 1100, 150], [500, 600, 700, 200],
    [0, 0, 0, 15], [1700, -600, 300, 41],
    [100, 1000, 300, 21], [900, 600, 300, 23], [500, 600, 700, 25],
    [510, 510, 510, 300],
  ];
  const operations = [];
  const motorPercent = new Map();
  let rawIndex = 0, colorMode = 0, gyroAngle = 45, time = 0, fixtureError;
  const sensorModes = new Map([
    ['color_reflected', 0], ['color_ambient', 1], ['color_id', 2],
    ['color_reflection_raw', 3], ['color_rgb_raw', 4], ['color_rgb', 4],
  ]);
  function response(op, args) {
    if (sensorModes.has(op)) colorMode = sensorModes.get(op);
    switch (op) {
      case 'motor': case 'motor_speed_percent':
        assert.equal(args.length, 2); motorPercent.set(args[0], Number(args[1])); return '';
      case 'motor_speed':
        motorPercent.set(args[0], Number(args[1]) / 10.5); return '';
      case 'motor_actual_speed': return String((motorPercent.get(args[0]) || 0) * 10.5);
      case 'motor_power': return String(motorPercent.get(args[0]) || 0);
      case 'motor_degrees': assert.equal(args.length, 4); return '';
      case 'motor_stop': assert.equal(args.length, 2); return '';
      case 'motor_busy': return '0';
      case 'encoder': return '123';
      case 'encoder_reset': return '';
      case 'time': time += 10; return String(time);
      case 'color_mode_set': assert.deepEqual(args, ['1', '4']); colorMode = Number(args[1]); return '';
      case 'color_mode': return String(colorMode);
      case 'color_reflected': return '42';
      case 'color_ambient': return '17';
      case 'color_id': return '5';
      case 'color_reflection_raw': return '317,701';
      case 'color_rgb_raw':
        assert(rawIndex < rawSamples.length, 'Unexpected additional raw RGB request');
        return rawSamples[rawIndex++].join(',');
      case 'color_rgb': return '10,20,30';
      case 'ultrasonic': return '31.75';
      case 'ultrasonic_inches': return '12.5';
      case 'ultrasonic_single': return '40.64';
      case 'ultrasonic_single_inches': return '16';
      case 'ultrasonic_listen': return '1';
      case 'touch': return '1';
      case 'gyro_angle': return String(gyroAngle);
      case 'gyro_rate': return '-12.5';
      case 'gyro_combined': return `${gyroAngle},-12.5`;
      case 'gyro_reset': gyroAngle = 0; return '';
      case 'ir_proximity': return '60';
      case 'ir_beacon':
        assert.equal(args[0], '4'); assert(['1', '4'].includes(args[1]));
        return args[1] === '1' ? '-17,63' : '0,128';
      case 'ir_remote':
        assert.equal(args[0], '4'); assert(['1', '4'].includes(args[1]));
        return args[1] === '1' ? '9' : '11';
      default: throw Error(`Unexpected operation: ${op}`);
    }
  }
  server = createServer(socket => {
    sockets.add(socket);
    socket.on('close', () => sockets.delete(socket));
    let pending = '', handshake = false;
    socket.on('data', data => {
      try {
        pending += data;
        for (;;) {
          const end = pending.indexOf('\n');
          if (end < 0) break;
          const raw = pending.slice(0, end); pending = pending.slice(end + 1);
          if (!handshake) {
            assert.equal(raw, 'HELLO\tsensor-token\t3'); handshake = true;
            socket.write('OK\n'); continue;
          }
          const [op, ...encoded] = raw.split('\t');
          const args = encoded.map(decodeURIComponent);
          operations.push([op, ...args]);
          socket.write('OK\t' + encodeURIComponent(response(op, args)) + '\n');
        }
      } catch (error) { fixtureError ||= error; socket.destroy(); }
    });
    socket.on('error', error => { fixtureError ||= error; });
  });
  await new Promise((done, reject) => {
    server.once('error', reject); server.listen(0, '127.0.0.1', done);
  });
  const child = spawn(exe, [], { env: {
    ...process.env, EV3STUDIO_PORT: String(server.address().port),
    EV3STUDIO_TOKEN: 'sensor-token', EV3STUDIO_ROBOT: '3',
  } });
  let stdout = '', stderr = '';
  child.stdout.on('data', data => { stdout += data; });
  child.stderr.on('data', data => { stderr += data; });
  const timeout = setTimeout(() => child.kill(), 10000);
  let code;
  try {
    code = await new Promise((done, reject) => { child.once('error', reject); child.once('close', done); });
  } finally { clearTimeout(timeout); }
  if (fixtureError) throw fixtureError;
  assert.equal(code, 0, stderr || stdout);
  assert.match(stdout, /sensor-api-ok/);
  assert.equal(rawIndex, rawSamples.length, 'All raw/HSV samples consumed');
  for (const op of ['motor_speed_percent', 'motor_actual_speed', 'motor_power',
    'color_reflection_raw', 'color_rgb_raw', 'color_mode_set', 'color_mode',
    'ultrasonic_inches', 'ultrasonic_single', 'ultrasonic_single_inches',
    'ultrasonic_listen', 'gyro_combined', 'ir_beacon', 'ir_remote',
    'motor', 'motor_speed', 'color_rgb']) {
    assert(operations.some(row => row[0] === op), `Missing ${op} operation`);
  }
  assert.deepEqual(operations.find(row => row[0] === 'motor_speed_percent'), ['motor_speed_percent', 'C', '42']);
  assert.deepEqual(operations.find(row => row[0] === 'motor_speed'), ['motor_speed', 'A', '210']);
  assert.deepEqual(operations.find(row => row[0] === 'motor_degrees'), ['motor_degrees', 'C', '35', '-90', '0']);
  assert.equal(operations.filter(row => row[0] === 'color_mode_set').length, 1,
    'Invalid mode rejected before transport');
  assert.equal(operations.filter(row => row[0] === 'ir_beacon').length, 2);
  assert.equal(operations.filter(row => row[0] === 'ir_remote').length, 2);
  assert.deepEqual(operations.slice(-4), ['A', 'B', 'C', 'D'].map(port => ['motor_stop', port, '1']),
    'Launcher stops all motors on exit');
  console.log(`Sensor API: passed (${operations.length} requests; raw channels, HSV calibration, modes, sensors, aliases, cleanup)`);
} finally {
  for (const socket of sockets) socket.destroy();
  if (server) await new Promise(done => server.close(done));
  rmSync(work, { recursive: true, force: true });
}
