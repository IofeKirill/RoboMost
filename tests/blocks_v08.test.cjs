'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path'),cp=require('node:child_process'),vm=require('node:vm');
const root=path.resolve(__dirname,'..'),base=root+'/resources/blocks/',g=require(base+'ev3-generator.js');
const literal=value=>({type:'literal',value});
const program=(body=[],extra={})=>({version:1,controller:'EV3',variables:[],functions:[],body,...extra});
const frontend=process.argv[2]||process.env.TASK_SYNTAX_FRONTEND;
function visibleToolbox(file,context){
 const source=fs.readFileSync(base+file,'utf8'),begin=source.indexOf('function category('),end=source.indexOf('const media=');
 context.RoboMostIcons=require(base+'ui-icons.js');
 assert(begin>=0&&end>begin);vm.runInNewContext(source.slice(begin,end),context);return context.toolbox();
}
test('the actual EV3, NXT, SPIKE and ZM sidebar factories expose a single Math entry',()=>{
 const builtins=require(base+'controls.js'),ev3=require(base+'ev3-blocks.js');
 const ev3Xml=visibleToolbox('app.js',{RoboMostBlocks:ev3,RoboMostCatalog:require(base+'ev3-catalog.js'),RoboBlocks:builtins,controller:'EV3',escape:ev3.escape});
 const check=xml=>{const labels=[...xml.matchAll(/<category\b[^>]*\bname="([^"]+)"/g)].map(m=>m[1]);assert.equal(labels.filter(s=>s==='Математика').length,1);assert(!labels.some(s=>/Операторы|Математика C\+\+/.test(s)));assert.equal((xml.match(/type="rc_arithmetic"/g)||[]).length,1);};
 check(ev3Xml);assert(!ev3Xml.includes('motor-sync')&&!ev3Xml.includes('Два мотора'));assert(ev3Xml.includes('ev3_std__atan2')||ev3Xml.includes(require(base+'ev3-catalog.js').byId['std::atan2'].type));
 for(const controller of ['NXT','SPIKE']){
  const profile=require(base+(controller==='NXT'?'nxt-catalog.js':'spike-catalog.js'));global.ControllerProfile=profile;const context={profile,controller,vex:false,RoboBlocks:require(base+'platform-controls.js'),escape:ev3.escape};
  vm.runInNewContext(fs.readFileSync(base+'platform-blocks.js','utf8'),context);context.RoboMostBlocks=context.NativePlatformBlocks(profile);check(visibleToolbox('platform-app.js',context));
 }
 const reference=JSON.parse(fs.readFileSync(base+'zmrobo-robocode-reference.json')),api=require(base+'zmrobo-controls.js');
 // Use the same registry fixture used by production registration, then actual
 // toolbox() rather than a second hand-maintained list of category strings.
 const noop=()=>{},Field=function(v){this.text_=v;};Field.register=noop;Field.prototype.init=noop;
 const B={Blocks:new Proxy({},{get:(t,k)=>t[k]||(t[k]={init:noop,domToMutation:noop})}),Colours:{},Field,FieldTextInput:Field,FieldVariable:Field,FieldVariableGetter:Field,Procedures:{getCallers:()=>[],allProcedureMutations:()=>[]},defineBlocksWithJsonArray(rows){for(const r of rows)this.Blocks[r.type]={init:noop};}};
 api.register(B,reference,require(base+'zmrobo-catalog.json'));for(const controller of ['E6','M6','E7'])check(api.toolbox(controller));
 assert.throws(()=>api.toolbox('H'),/H-RCU больше не поддерживается/);
});

test('one to sixteen named tasks generate only the public task surface',()=>{
 for(const count of [1,2,3,16]){
  const tasks=Array.from({length:count},(_,i)=>({id:String(i+1),name:'Action'+(i+1),body:[]})),result=g.generate(program([{type:'taskStart',id:String(count)},{type:'taskStop',id:String(count)},{type:'taskWait',id:String(count)}],{tasks}));
  assert.deepEqual(result.errors,[]);assert(!/TaskGate|TaskSlot|rm_run|rm_taskBody|namespace RoboMostProgram/.test(result.code));assert(!result.code.includes('blocks_runtime.h'),'task plumbing does not add the blocks helper header');
  assert.equal((result.code.match(/^task Action\d+\(\) \{/gm)||[]).length,count);assert(result.code.includes('startTask(Action'+count+');'));assert(result.code.includes('stopTask(Action'+count+');'));assert(result.code.includes('waitTask(Action'+count+');'));
 }
});

test('global-name hygiene remaps raw identifier tokens but preserves comments, literals and qualified C APIs',()=>{
 const source='// time remains in a comment\ntime.Set(4);\n/* time */ const char *text = "time";\nconst char *raw = R"tag(time and \")tag";\n(void)::time(nullptr);\nif (!rm_task2.Get().Valid()) throw std::runtime_error("missing time");';
 const result=g.generate(program([{type:'raw',source}],{variables:[{id:'time',name:'time'},{id:'timeValue',name:'timeValue'}],tasks:[{id:'2',name:'Monitor',body:[]}]}));
 assert.deepEqual(result.errors,[]);assert(result.code.includes('RoboMost::Variable timeValue2{'));assert(result.code.includes('timeValue2.Set(4)'));assert(result.code.includes('// time remains in a comment'));assert(result.code.includes('/* time */'));assert(result.code.includes('"time"'));assert(result.code.includes('R"tag(time and \")tag"'));assert(result.code.includes('::time(nullptr)'));assert(result.code.includes('taskHandle(Monitor).Valid()'));
});

test('actual generated named tasks preprocess, compile and execute stop/restart/wait with global values and custom functions',()=>{
 assert(frontend&&fs.existsSync(frontend),'Pass task_syntax_tests as argv[2] or TASK_SYNTAX_FRONTEND');
 const dir=fs.mkdtempSync(path.join(os.tmpdir(),'robomost-blocks-v08-'));
 try{
  const ast=JSON.parse(fs.readFileSync(root+'/tests/fixtures/blocks_v08_ast.json')),result=g.generate(ast);assert.deepEqual(result.errors,[]);assert.equal(fs.readFileSync(root+'/tests/fixtures/blocks_v08_generated.cpp','utf8'),result.code);
  const source=dir+'/source.cpp',prepared=dir+'/prepared.cpp',object=dir+(process.platform==='win32'?'/generated.obj':'/generated.o'),harness=dir+'/harness.cpp',exe=dir+'/generated'+(process.platform==='win32'?'.exe':'');fs.writeFileSync(source,result.code);
  let run=cp.spawnSync(frontend,['--prepare',source,prepared],{encoding:'utf8'});assert.equal(run.status,0,run.stderr||run.stdout);
  fs.writeFileSync(harness,'#include "blocks_runtime.h"\n#include <iostream>\nint GeneratedV08Main();\nextern RoboMost::Variable timeValue,ready,result;\nint main(){int value=GeneratedV08Main();ev3studio::detail::Shutdown();if(value||RoboMost::Number(timeValue.Get())<100||RoboMost::Number(ready.Get())!=1||RoboMost::Number(result.Get())!=49)return 1;std::cout<<"generated group stop restart custom-function: pass\\n";}\n');
  const cxx=process.env.CXX||'g++',msvc=/(?:^|[\\/])cl(?:\.exe)?$/i.test(cxx);const compileArgs=msvc?['/nologo','/std:c++17','/EHsc','/utf-8','/I'+root+'/runtime','/Dmain=GeneratedV08Main','/c',prepared,'/Fo'+object]:['-std=c++17','-O0','-pthread','-I'+root+'/runtime','-Dmain=GeneratedV08Main','-c',prepared,'-o',object];run=cp.spawnSync(cxx,compileArgs,{encoding:'utf8'});assert.equal(run.status,0,run.stderr||run.stdout);
  const runtime=['runtime','screen','screen_api','extra_api','device_config','sensor_api'].map(f=>root+'/runtime/'+f+'.cpp');
  const linkArgs=msvc?['/nologo','/std:c++17','/EHsc','/utf-8','/I'+root+'/runtime',harness,object,...runtime,'/Fe'+exe,'/link','ws2_32.lib','winmm.lib']:['-std=c++17','-O0','-pthread','-I'+root+'/runtime',harness,object,...runtime,'-o',exe,...(process.platform==='win32'?['-lws2_32','-lwinmm']:[])];run=cp.spawnSync(cxx,linkArgs,{encoding:'utf8'});assert.equal(run.status,0,run.stderr||run.stdout);
  run=cp.spawnSync(exe,[],{encoding:'utf8',timeout:10000,env:{...process.env,EV3STUDIO_PORT:'',EV3STUDIO_TOKEN:''}});assert.equal(run.status,0,run.stderr||run.stdout);assert.match(run.stdout,/generated group stop restart custom-function: pass/);
 }finally{fs.rmSync(dir,{recursive:true,force:true});}
});
