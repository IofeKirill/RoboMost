// Compile the actual examples users can copy from command help. No npm dependencies.
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const exporter = process.argv[2];
const frontend = process.argv[3];
assert(exporter, 'Pass the command_help_tests executable');
const work = mkdtempSync(join(tmpdir(), 'ev3-command-examples-'));
try {
  const metadata = join(work, 'commands.json');
  const exportResult = spawnSync(exporter, ['--export', metadata], {
    encoding: 'utf8', env: { ...process.env, QT_QPA_PLATFORM: 'offscreen' },
  });
  assert.equal(exportResult.status, 0, exportResult.stderr || exportResult.stdout);
  const commands = JSON.parse(readFileSync(metadata, 'utf8'));
  const compiler = process.env.CXX || 'g++';
  const msvc = /^cl(?:\.exe)?$/i.test(basename(compiler));
  const failures = [];
  let next = 0;
  async function worker() {
    while (next < commands.length) {
      const index = next++;
      const command = commands[index];
      const source = join(work, `example-${index}.cpp`);
      writeFileSync(source, command.example + '\n');
      if (frontend) {
        const transformed = join(work, `example-${index}-prepared.cpp`);
        const result = spawnSync(frontend, ['--prepare', source, transformed], { encoding: 'utf8' });
        if (result.status !== 0) {
          failures.push({ id: command.id, output: result.stderr || result.stdout });
          continue;
        }
        writeFileSync(source, readFileSync(transformed));
      }
      const args = msvc
        ? ['/nologo', '/std:c++17', '/EHsc', '/utf-8', '/Zs', '/FI' + join(root, 'runtime/ev3.h'), source]
        : ['-std=c++17', '-fsyntax-only', '-include', join(root, 'runtime/ev3.h'), source];
      const result = await new Promise(resolveResult => {
        const child = spawn(compiler, args, { cwd: work });
        let output = '';
        child.stdout.on('data', data => { output += data; });
        child.stderr.on('data', data => { output += data; });
        child.once('error', error => resolveResult({ code: -1, output: error.message }));
        child.once('close', code => resolveResult({ code, output }));
      });
      if (result.code !== 0) failures.push({ id: command.id, output: result.output });
    }
  }
  await Promise.all([worker(), worker()]);
  for (const failure of failures) console.error(`${failure.id}:\n${failure.output}`);
  console.log(`${commands.length} real help examples compiled; ${failures.length} failures`);
  assert.equal(failures.length, 0, 'Help examples must compile against the installed public API');
} finally {
  rmSync(work, { recursive: true, force: true });
}
