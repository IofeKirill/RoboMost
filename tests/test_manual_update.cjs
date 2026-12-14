'use strict';
const assert=require('node:assert/strict');
const helper=require('../resources/desktop-update.cjs');
const crypto=require('node:crypto'),fs=require('node:fs'),vm=require('node:vm');
const {privateKey,publicKey}=crypto.generateKeyPairSync('ed25519');
const pub=publicKey.export({type:'spki',format:'der'}).subarray(-32);
const code=fs.readFileSync(require.resolve('../resources/desktop-update.cjs'),'utf8');
const sandbox={module:{},require,__dirname,process,Buffer,console};
vm.runInNewContext(code.replace(/const pin='[a-f0-9]{64}';/,"const pin='"+crypto.createHash('sha256').update(pub).digest('hex')+"';"),sandbox);
const test=sandbox.module.exports;
const release={schema:1,product:'RoboMost',platform:process.platform==='darwin'?'macos-'+process.arch:'linux-x64',version:'1.0.1',channel:'stable',notes:'Тест',size:9,sha256:'f'.repeat(64)};
function signed(obj) {
    const data=Buffer.from(JSON.stringify(obj));
    return Buffer.from(JSON.stringify({alg:'Ed25519',publicKey:pub.toString('base64'),payload:data.toString('base64'),signature:crypto.sign(null,data,privateKey).toString('base64')}));
}
assert.throws(()=>helper.release(signed(release)));
assert.equal(test.release(signed(release)).version,'1.0.1');
for(const invalid of [{platform:'other'},{sha256:'1'},{size:-1},{version:'1.0.1/../agent'},{channel:'dev'}])
    assert.throws(()=>test.release(signed({...release,...invalid})));
assert.equal(helper.newer('1.10.0','1.9.9'),true);
assert.equal(helper.newer('1.0.0','1.0.0'),false);
assert.equal(helper.newer('1.0.0','2.1.1'),false);
console.log('Signed manual update checks passed',release.platform);
