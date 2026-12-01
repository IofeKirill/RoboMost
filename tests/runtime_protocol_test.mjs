// Integration test for the standalone C++ TCP client; no npm dependencies.
import { createServer } from 'node:net';
import { spawnSync, spawn } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const work = mkdtempSync(join(tmpdir(), 'ev3-runtime-test-'));
const exe = join(work, process.platform === 'win32' ? 'program.exe' : 'program');
const compiler = process.env.CXX || 'g++';
const build = spawnSync(compiler, ['-std=c++17', '-pthread', '-Wall', '-Wextra', '-I'+join(root,'runtime'), join(root,'tests/runtime_sample.cpp'), join(root,'runtime/runtime.cpp'), join(root,'runtime/launcher.cpp'), ...['screen.cpp','screen_api.cpp','extra_api.cpp','device_config.cpp','sensor_api.cpp'].map(file=>join(root,'runtime',file)), '-o', exe, ...(process.platform === 'win32' ? ['-lws2_32'] : [])], {encoding:'utf8'});
if (build.status !== 0) throw Error(build.stderr);
const operations = []; let time = 0, error = null;
const server = createServer(socket => {
  let pending = '', handshake = false;
  socket.on('data', data => {
    pending += data;
    for (;;) {
      const end = pending.indexOf('\n'); if(end < 0) break;
      const raw = pending.slice(0,end); pending = pending.slice(end+1);
      if (!handshake) { assert.equal(raw, 'HELLO\ttest-token\t2'); handshake = true; socket.write('OK\n'); continue; }
      const [op,...encoded] = raw.split('\t'); const args = encoded.map(decodeURIComponent);
      operations.push([op,...args]); let value = '';
      if(op === 'time') { time += 10; value = String(time); }
      if(op === 'encoder') value = '123';
      if(op === 'motor_busy') value = '0';
      if(op === 'color_reflected') value = '77';
      if(op === 'color_rgb') value = '10,20,30';
      socket.write('OK\t'+encodeURIComponent(value)+'\n');
    }
  });
  socket.on('error', value => { error=value; });
});
await new Promise(done => server.listen(0,'127.0.0.1',done));
try {
  const port = server.address().port;
  const child = spawn(exe,[],{env:{...process.env,EV3STUDIO_PORT:String(port),EV3STUDIO_TOKEN:'test-token',EV3STUDIO_ROBOT:'2'}});
  let stdout='',stderr=''; child.stdout.on('data',d=>stdout+=d); child.stderr.on('data',d=>stderr+=d);
  const timeout = setTimeout(()=>child.kill(),10000);
  const code = await new Promise((done,reject)=>{child.on('error',reject);child.on('close',done);}); clearTimeout(timeout);
  assert.equal(code,0,stderr); assert.match(stdout,/runtime-ok/);
  assert(operations.some(row=>row[0]==='screen_frame'&&/^[0-9a-f]{5888}$/i.test(row[1])&&!/^0+$/.test(row[1])));
  assert(operations.some(row=>row[0]==='watch'&&row[1]==='Коэффициент kP'&&row[2]==='0.125'));
  assert(operations.some(row=>row[0]==='mail_send'&&row[2]==='text'&&row[3]==='Текст'));
  assert(operations.some(row=>row[0]==='mail_send'&&row[2]==='number'&&row[3]==='42'));
  assert(operations.some(row=>row[0]==='mail_send'&&row[2]==='bool'&&row[3]==='1'));
  assert.equal(operations.filter(row=>row[0]==='motor_stop').length,4);
  assert.equal(error,null);
  console.log(`Runtime protocol: passed (${operations.length} requests, C++ tasks, UTF-8, mailbox types, motor cleanup)`);
} finally { server.close(); rmSync(work,{recursive:true,force:true}); }
