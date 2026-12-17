'use strict';
// Started only by the explicit Check for updates action. Never run remote scripts.
const fs=require('node:fs'), path=require('node:path'), https=require('node:https');
const {spawn,execFileSync:exec}=require('node:child_process');
const {createHash,createPublicKey,verify}=require('node:crypto');
const {setTimeout:pause}=require('node:timers/promises');
const site='https://iofe-school.ru';
const pin='83ce001272e04b1197adc927c591d2f943176094217c70b20df3bca4a31092d1';
const mac=process.platform==='darwin';
const platform=mac?'macos-'+process.arch:'linux-x64';
const root=path.resolve(__dirname,mac?'../../..':'..');
const output=m=>process.stdout.write(JSON.stringify(m)+'\n');
function requireOK(ok,msg='invalid release'){ if(!ok)throw Error(msg); }
function version(v){
    requireOK(typeof v==='string' && /^[1-9]\d{0,5}\.(?:0|[1-9]\d{0,5})\.(?:0|[1-9]\d{0,5})$/.test(v));
    return v.split('.').map(Number);
}
function newer(v,old){
    const a=version(v), b=version(old);
    return (a[0]-b[0]||a[1]-b[1]||a[2]-b[2])>0;
}
function release(raw){
    requireOK(raw.length>0&&raw.length<=65536);
    const o=JSON.parse(raw);
    const dec=s=>{const b=Buffer.from(s,'base64');requireOK(b.toString('base64')===s);return b;};
    const key=dec(o.publicKey), data=dec(o.payload), sig=dec(o.signature);
    requireOK(o.alg==='Ed25519'&&sig.length===64&&key.length===32&&createHash('sha256').update(key).digest('hex')===pin);
    const pk=createPublicKey({type:'spki',format:'der',key:Buffer.concat([Buffer.from('302a300506032b6570032100','hex'),key])});
    requireOK(verify(null,data,pk,sig));
    const r=JSON.parse(data);
    version(r.version);
    requireOK(r.schema===1&&r.product==='RoboMost'&&r.platform===platform&&r.channel==='stable');
    requireOK(typeof r.notes==='string'&&Buffer.byteLength(r.notes)<=8192);
    requireOK(Number.isSafeInteger(r.size)&&r.size>0&&r.size<=4294967296&&typeof r.sha256==='string'&&/^[a-f0-9]{64}$/.test(r.sha256));
    return r;
}
function filename(v){return 'RoboMost-'+v+'-'+(mac?'macOS-'+process.arch+'.dmg':'Linux-x64.zip');}
function get(url,timeout){
    return new Promise((resolve,reject)=>{
        const req=https.get(site+url,{headers:{'Accept-Encoding':'identity'},rejectUnauthorized:true,agent:false,signal:AbortSignal.timeout(timeout)},res=>{
            if(res.statusCode!==200){res.destroy();reject(Error('HTTP '+res.statusCode));return;}
            resolve(res);
        });
        req.setTimeout(30000,()=>req.destroy(Error('timeout')));req.on('error',reject);
    });
}
async function check(current,stage){
    const resp=await get('/static/program/updates/'+platform+'/stable.json',20000);
    let bytes=Buffer.alloc(0);
    for await(const b of resp){requireOK(bytes.length+b.length<=65536);bytes=Buffer.concat([bytes,b]);}
    const r=release(bytes);
    if(!newer(r.version,current))return output({status:'current'});
    fs.writeFileSync(path.join(stage,'index.json'),bytes,{mode:0o600,flag:'wx'});
    output({status:'new',version:r.version,size:r.size,notes:r.notes});
}
function writable(r,stage){
    const dir=path.dirname(root);
    fs.accessSync(dir,fs.constants.W_OK|fs.constants.X_OK);
    requireOK(fs.realpathSync(root)===root);
    if(mac){
        requireOK(root.endsWith('.app')&&!root.startsWith('/Volumes/')&&!root.includes('/AppTranslocation/'));
        requireOK(fs.statSync(root).uid===process.getuid()||!!(fs.statSync(dir).mode&0o020));
    }else{
        requireOK(path.basename(root)==='robomost-alpha'&&fs.readFileSync(path.join(root,'.robomost-installation'),'utf8').trim()==='RoboMost Alpha linux-x86_64');
        requireOK(fs.existsSync('/usr/bin/unzip')||fs.existsSync('/usr/bin/python3'));
    }
    const available=p=>{const f=fs.statfsSync(p);return f.bavail*f.bsize;};
    requireOK(available(stage)>r.size+(64<<20));
    const same=fs.statSync(stage).dev===fs.statSync(dir).dev;
    requireOK(available(dir)>r.size*(mac?3:4)+(same?r.size*(mac?1:2):0));
}
async function transfer(input,r,file){
    const hash=createHash('sha256');let count=0,last=-1,fd;
    if(file)fd=fs.openSync(file,'wx',0o600);
    try{
        for await(const b of input){
            count+=b.length;requireOK(count<=r.size);hash.update(b);
            if(file){
                let off=0;
                while(off<b.length){const n=fs.writeSync(fd,b,off,b.length-off);requireOK(n>0);off+=n;}
                const pct=Math.floor(count*100/r.size);
                if(pct!==last){last=pct;output({percent:pct,bytes:count,total:r.size});}
            }
        }
        requireOK(count===r.size&&hash.digest('hex')===r.sha256);
    }finally{if(fd!==undefined)fs.closeSync(fd);}
}
function cleanEnv(){
    const env={...process.env,PATH:'/usr/bin:/bin:/usr/sbin:/sbin'};
    for(const k of Object.keys(env))if(/^(?:NODE_|DYLD_|LD_LIBRARY_PATH|QTWEBENGINE|QT_PLUGIN_PATH|QT_QPA_PLATFORM|PYTHON|UNZIP|ZIPINFO|TAR_OPTIONS|XZ_OPT|BASH_ENV)/.test(k))delete env[k];
    return env;
}
function run(file,args,options={}){
    return exec(file,args,{timeout:1800000,env:cleanEnv(),stdio:['ignore','pipe','pipe'],...options});
}
function linuxInstall(file,r,lang){
    const script=path.join(path.dirname(file),'release.run');
    const member='RoboMost-'+r.version+'-Linux-x64.run';
    const fd=fs.openSync(script,'wx',0o600);
    try{
        const opts={stdio:['ignore',fd,'pipe']};
        if(fs.existsSync('/usr/bin/unzip'))run('/usr/bin/unzip',['-p',file,member],opts);
        else run('/usr/bin/python3',['-I','-S','-c','import sys,zipfile,shutil;shutil.copyfileobj(zipfile.ZipFile(sys.argv[1]).open(sys.argv[2]),sys.stdout.buffer)',file,member],opts);
    }finally{fs.closeSync(fd);}
    requireOK(fs.statSync(script).size>0);
    run('/bin/sh',[script,'--prefix',path.dirname(root),'--lang',lang]);
}
function macInstall(file,r){
    const mount=fs.mkdtempSync(path.join(path.dirname(file),'volume-'));
    const tmp=fs.mkdtempSync(path.join(path.dirname(root),'.RoboMost-upgrade-'));
    const fresh=path.join(tmp,'RoboMost.app');
    let mounted=false,swapped=false;
    try{
        run('/usr/bin/hdiutil',['attach','-nobrowse','-readonly','-mountpoint',mount,file]);mounted=true;
        const app=path.join(mount,'RoboMost.app');
        requireOK(fs.lstatSync(app).isDirectory());
        run('/usr/bin/ditto',[app,fresh]);
        run('/usr/bin/codesign',['--verify','--deep','--strict',fresh]);
        const bin=path.join(fresh,'Contents/MacOS/RoboMost');
        const env={...cleanEnv(),QT_QPA_PLATFORM:'offscreen'};
        requireOK(run(bin,['--version'],{env,timeout:60000}).toString().trim()==='RoboMost '+r.version);
        run(bin,['--check-installation'],{env,timeout:60000});
        // Swap two bundles atomically on the same volume. No elevated helper.
        run(path.join(root,'Contents/Resources/python/bin/python3'),['-I','-S','-c',
            'import os,ctypes,sys; swap=ctypes.CDLL(None,use_errno=True).renamex_np; sys.exit(0 if swap(os.fsencode(sys.argv[1]),os.fsencode(sys.argv[2]),2)==0 else 1)',fresh,root]);
        swapped=true;
    }finally{
        if(mounted)try{run('/usr/bin/hdiutil',['detach',mount]);}catch{ /* read-only mount */ }
        if(!mounted||!fs.existsSync(path.join(mount,'RoboMost.app')))try{fs.rmdirSync(mount);}catch{}
        if(!swapped)fs.rmSync(tmp,{recursive:true,force:true});
    }
    return tmp;
}
async function install(r,file,pid,lang,stage){
    let backup,failed=false;
    for(let i=0;;i++){
        try{process.kill(pid,0);}catch(e){if(e.code==='ESRCH')break;throw e;}
        if(i>600)throw Error('Application still running');
        await pause(200);
    }
    try{
        await transfer(fs.createReadStream(file),r);
        if(mac)backup=macInstall(file,r);else linuxInstall(file,r,lang);
    }catch(e){failed=true;}
    const env=cleanEnv();
    if(failed)env.ROBOMOST_UNIX_UPDATE_FAILED='1';
    const cmd=mac?path.join(root,'Contents/MacOS/RoboMost'):path.join(root,'robomost');
    const child=spawn(cmd,[],{cwd:process.env.HOME||'/',env,stdio:'ignore',detached:true});
    await new Promise((ok,no)=>{child.once('spawn',ok);child.once('error',no);});
    child.unref();
    if(backup)fs.rmSync(backup,{recursive:true,force:true});
    for(const n of ['index.json','release.run',filename(r.version)])fs.rmSync(path.join(stage,n),{force:true});
    process.chdir('/');try{fs.rmdirSync(stage);}catch{}
}
async function main(){
    const [current,stage,pid,lang,op]=process.argv.slice(2);
    requireOK((mac&&['x64','arm64'].includes(process.arch))||(process.platform==='linux'&&process.arch==='x64'));
    version(current);
    requireOK(path.isAbsolute(stage)&&/^RoboMostUpdate-[A-Za-z0-9]+$/.test(path.basename(stage))&&fs.lstatSync(stage).isDirectory());
    const st=fs.statSync(stage);
    requireOK(st.uid===process.getuid()&&(st.mode&0o077)===0&&process.getuid()!==0);
    requireOK(/^[1-9]\d*$/.test(pid)&&+pid<=2147483647);
    if(op==='check')return check(current,stage);
    const r=release(fs.readFileSync(path.join(stage,'index.json')));
    requireOK(newer(r.version,current));
    const file=path.join(stage,filename(r.version));
    if(op==='download'){
        writable(r,stage);
        await transfer(await get('/static/program/downloads/'+filename(r.version),3600000),r,file);
        return output({status:'ready'});
    }
    requireOK(op==='install');
    return install(r,file,+pid,lang,stage);
}
if(require.main===module)main().catch(e=>{console.error(e.message);process.exitCode=1;});
else module.exports={release,newer,filename,transfer,macInstall,linuxInstall};
