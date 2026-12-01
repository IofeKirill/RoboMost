const {createRequire} = require('node:module');
const {join, resolve} = require('node:path');
const [target, dependencyPath] = process.argv.slice(2);
const root = dependencyPath ? resolve(dependencyPath) : __dirname;
const dependencies = createRequire(join(root, 'package.json'));
const entries = ['vision-optics', 'vision', 'mounts'];
if (target === 'browser') entries.push('vision-screen', 'vision-field', 'vision-card-visual');

dependencies('esbuild').build({
  bundle: true,
  format: 'iife',
  globalName: 'CameraFeatures',
  write: false,
  nodePaths: [root],
  external: ['cannon-es', 'three'],
  stdin: {
    contents: entries.map(module => `export * from './src/${module}.js';`).join('\n'),
    resolveDir: __dirname,
  },
}).then(result => process.stdout.write(result.outputFiles[0].text)).catch(() => process.exitCode = 1);
