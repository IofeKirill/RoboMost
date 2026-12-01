// Executes genuine NXC syntax through the bounded 2D adapter and native TCP runtime.
import {createServer} from 'node:net';
import {spawnSync,spawn} from 'node:child_process';
import {mkdtempSync,rmSync,writeFileSync,readFileSync,mkdirSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join,dirname,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
const root=resolve(dirname(fileURLToPath(import.meta.url)),'..'),work=mkdtempSync(join(tmpdir(),'nxc-runtime-'));
const prepare=process.env.NXC_PREPARE;if(!prepare)throw Error('Set NXC_PREPARE to the nxc_compiler_tests executable.');
const cxx=process.env.CXX||'g++';let checks=0;
const check=(value,message)=>{checks++;assert(value,message);};
function build(source,name){const dir=join(work,name);const p=spawnSync(prepare,['--prepare',source,dir],{encoding:'utf8'});assert.equal(p.status,0,p.stderr);const generated=p.stdout.trim(),object=join(work,name+'.o'),exe=join(work,name+'.exe');
 const student=spawnSync(cxx,['-std=c++17','-pthread','-O0','-Dmain=ev3_user_main','-c',generated,'-o',object],{encoding:'utf8'});assert.equal(student.status,0,student.stderr);
 const link=spawnSync(cxx,['-std=c++17','-pthread',object,...objects,'-o',exe],{encoding:'utf8'});assert.equal(link.status,0,link.stderr);return exe;}
const objects=[];
for(const file of ['runtime.cpp','launcher.cpp','screen.cpp','screen_api.cpp','extra_api.cpp','device_config.cpp','sensor_api.cpp']){const object=join(work,file+'.o');const r=spawnSync(cxx,['-std=c++17','-pthread','-O0','-c',join(root,'runtime',file),'-o',object],{encoding:'utf8'});assert.equal(r.status,0,r.stderr);objects.push(object);}
const operations=[];let time=0,error=null;const mail=new Map();const encoders={A:0,B:0,C:0};
const server=createServer(socket=>{let pending='',handshake=false;socket.on('data',data=>{pending+=data;for(;;){const end=pending.indexOf('\n');if(end<0)break;const raw=pending.slice(0,end);pending=pending.slice(end+1);if(!handshake){check(raw==='HELLO\tnxc-test-token\t0','Authenticated NXT runtime handshake');handshake=true;socket.write('OK\n');continue;}const [op,...encoded]=raw.split('\t'),args=encoded.map(decodeURIComponent);operations.push([op,...args]);let value='';
 if(op==='time')value=String(time++);
 if(op==='encoder')value=String(encoders[args[0]]);
 if(op==='motor_busy')value='0';
 if(op==='motor_power'||op==='motor_actual_speed')value='0';
 if(op==='motor_degrees')encoders[args[0]]+=+args[2];
 if(op==='sensor_values')value=({'1':'73','2':'4095,0,0,0','3':'27','4':'42'})[args[0]];
 if(op==='buttons')value='2';
 if(op==='battery_voltage')value='7.2';
 if(op==='mail_send'){let q=mail.get(args[0])||[];q.push(args[2]);mail.set(args[0],q);}
 if(op==='mail_available')value=(mail.get(args[0])||[]).length?'1':'0';
 if(op==='mail_read')value=(mail.get(args[0])||[]).shift()||'';
 if(op==='nxt_mail_write'){const key='nxt/'+args[0],q=mail.get(key)||[];if(q.length>=5)q.shift();q.push(args[1]);mail.set(key,q);value='0';}
 if(op==='nxt_mail_read'){const q=mail.get('nxt/'+args[0])||[];value=q.length?'0|'+(args[1]==='1'?q.shift():q[0]):'64|';}
 if(op==='nxt_sensor_kind')value='nxt_i2c';
 if(op==='nxt_i2c')value=args[1]==='1'?'0|2a':'0|';

 socket.write('OK\t'+encodeURIComponent(value)+'\n');}});socket.on('error',e=>{if(e.code!=='ECONNRESET')error=e;});});
await new Promise(done=>server.listen(0,'127.0.0.1',done));
mkdirSync(join(work,'brick-data'));
writeFileSync(join(work,'studio-config.txt'),'controller=NXT\n');
async function run(exe){const child=spawn(exe,[],{env:{...process.env,EV3STUDIO_DATA_DIR:join(work,'brick-data'),EV3STUDIO_PORT:String(server.address().port),EV3STUDIO_TOKEN:'nxc-test-token',EV3STUDIO_ROBOT:'0',EV3STUDIO_CONFIG:join(work,'studio-config.txt')}});let stderr='';child.stderr.on('data',data=>stderr+=data);const timer=setTimeout(()=>child.kill(),15000);const code=await new Promise((done,reject)=>{child.on('error',reject);child.on('close',done);});clearTimeout(timer);return {code,stderr};}
try{
 const executable=build(join(root,'tests/nxt_runtime_sample.nxc'),'sample');const result=await run(executable);check(result.code===0,result.stderr);
 const text=operations.filter(x=>x[0]==='screen_text').map(x=>x[3]);check(!text.some(x=>x.startsWith('FAIL')),text.join('\n'));check(text.includes('nxc-runtime-ok'),'NXC program reaches completion');check(text.includes('restart-ok'),'A task can restart itself');check(text.includes('UTF-8: Привет'),'UTF-8 survives protocol framing');
 check(operations.some(x=>x[0]==='sensor_mode_set'&&x[1]==='1'&&x[2]==='reflected'),'Zero-based NXC sensor becomes native input one');check(operations.some(x=>x[0]==='sensor_mode_set'&&x[1]==='3'&&x[2]==='dB'),'NXC SetSensorSound true selects dB');
 const powers=operations.filter(x=>x[0]==='motor');check(powers.some(x=>x[1]==='A'&&x[2]==='17')&&powers.some(x=>x[1]==='C'&&x[2]==='17'),'OUT_AC addresses only A and C');
 check(operations.some(x=>x[0]==='motor_degrees'&&x[1]==='B'&&x[3]==='90')&&operations.some(x=>x[0]==='motor_degrees'&&x[1]==='C'&&x[3]==='90'),'RotateMotor addresses B and C concurrently');
 check(operations.some(x=>x[0]==='nxt_screen_frame'&&x[1].length===1600&&x[1].startsWith('01')&&/^0+$/.test(x[1].slice(2))),'NXT screen uses exactly 100x64 vertical pages with bottom-origin coordinates');check(!operations.some(x=>x[0]==='screen_frame'),'NXT never emits EV3 frame dimensions');check(operations.some(x=>x[0]==='tone'&&x[1]==='440'&&x[3]==='100'),'NXC sound volume 4 maps to full volume');
 const failure=join(work,'failure.nxc');writeFileSync(failure,'task main(){int a[]={1};NumOut(0,0,a[2]);}');const bad=await run(build(failure,'bounds'));check(bad.code===1&&bad.stderr.includes('индекс массива'),'Out-of-range array access propagates from native NXC task');
 const background=join(work,'background.nxc');writeFileSync(background,'bool done=false;task worker(){int a[]={1};done=a[2];}task main(){StartTask(worker);while(!done){Wait(1);}}');const failedWorker=await run(build(background,'background'));check(failedWorker.code===1&&failedWorker.stderr.includes('индекс массива'),'A failed background NXC task interrupts a waiting main task');
 const extended=join(work,'extended.nxc');writeFileSync(extended,`#include "RoboMostNXT.h"
void verify(bool value,string message){if(!value)TextOut(0,0,StrCat("FAIL ",message));}
task main(){
 byte handle;unsigned int count=0;string text;long number=123456;long result=0;
 DeleteFile("persist.txt");verify(CreateFile("persist.txt",64,handle)==0,"create");
 verify(Write(handle,number)==0,"binary write");verify(WriteLnString(handle,"hello",count)==0,"line write");verify(count==7,"CR LF length");
 verify(DeleteFile("persist.txt")==LDR_FILEISBUSY,"busy delete");CloseFile(handle);
 verify(OpenFileRead("persist.txt",count,handle)==0,"open");verify(count==11,"file size");
 verify(Read(handle,result)==0 && result==number,"binary read");verify(ReadLnString(handle,text)==0 && text=="hello","line read");verify(ReadLnString(handle,text)==LDR_EOF,"EOF");CloseFile(handle);
 byte bytes[]={0,128,255};byte reply[];bool sending=false;bool available=false;
 ConnectRobot("second",1);verify(SendRemoteNumber(1,0,-42)==0,"remote send");verify(ReceiveRemoteNumber(0,false,result)==0 && result==-42,"remote peek");verify(ReceiveRemoteNumber(0,true,result)==0 && result==-42,"remote clear");verify(ReceiveRemoteNumber(0,true,result)==64,"empty queue");
 SendMessage(1,"local");verify(ReceiveRemoteString(1,true,text)==0 && text=="local","shared local remote mailbox");
 SendRemoteBool(1,2,true);verify(ReceiveMessage(2,true,text)==0 && StrIndex(text,0)==1,"remote bool binary");
 UseRS485();SendRS485Bool(true);RS485Read(reply);verify(ArrayLen(reply)==2 && reply[0]==1 && reply[1]==0,"RS485 bool framing");SendRS485Number(42);RS485Read(reply);verify(ArrayLen(reply)==5 && reply[0]==42 && reply[4]==0,"RS485 number framing");verify(RS485Write(bytes)==0,"rs485 write");verify(RS485DataAvailable(),"rs485 available");verify(RS485Read(reply)==0 && ArrayLen(reply)==3 && reply[2]==255 && reply[1]==128,"binary rs485");
 byte request[]={2,0x42};SetSensorLowspeed(IN_1);verify(I2CWrite(IN_1,1,request)==0,"i2c request");verify(I2CRead(IN_1,1,reply)==0 && reply[0]==42,"i2c response");
 int values[]={3,1,2};int sorted[];verify(ArraySum(values,0,3)==6,"array sum");ArraySort(sorted,values,0,3);verify(sorted[0]==1 && sorted[2]==3,"array sort");verify(RoundNumber(-2.5)==-3,"round");
 verify(LogOpen("measure.txt",64)==0,"log open");verify(LogValueAtTime(42)==0,"log entry");verify(LogClose()==0,"log close");
 SetVolume(2);verify(Volume()==2,"volume");SetSleepTimeout(5);verify(SleepTimeout()==5,"sleep config");SetSleepTimeout(0);
 TextOut(0,0,"extended-ok");}
`);
 const ext=await run(build(extended,'extended'));check(ext.code===0,ext.stderr);check(!operations.some(x=>x[0]==='screen_text'&&x[3].startsWith('FAIL')),JSON.stringify(operations.filter(x=>x[0]==='screen_text')));check(operations.some(x=>x[0]==='screen_text'&&x[3]==='extended-ok'),'Extended API reaches completion');
 const concurrent=join(work,'concurrent-files.nxc');writeFileSync(concurrent,`bool doneA=false;bool doneB=false;
 void writeFile(string name){byte h;unsigned int count;DeleteFile(name);if(CreateFile(name,32,h)==0){WriteLnString(h,"data",count);CloseFile(h);}}
 task first(){writeFile("first.txt");doneA=true;}task second(){writeFile("second.txt");doneB=true;}
 task main(){StartTask(first);StartTask(second);while(!doneA || !doneB){Wait(1);}TextOut(0,0,"concurrent-files-ok");}`);const concurrentResult=await run(build(concurrent,'concurrent-files'));check(concurrentResult.code===0,concurrentResult.stderr);check(operations.some(x=>x[0]==='screen_text'&&x[3]==='concurrent-files-ok'),'Concurrent file tasks cannot deadlock at cooperative checkpoints');
 const persistent=join(work,'persistent.nxc');writeFileSync(persistent,'task main(){byte handle;unsigned int count;long value=0;if(OpenFileRead("persist.txt",count,handle)==0){Read(handle,value);CloseFile(handle);}if(value==123456)TextOut(0,0,"persistent-ok");}');const persisted=await run(build(persistent,'persistent'));check(persisted.code===0,persisted.stderr);check(operations.some(x=>x[0]==='screen_text'&&x[3]==='persistent-ok'),'Files survive a second virtual program process');
 check(error===null,String(error));console.log(`NXT runtime protocol: ${checks} checks passed (${operations.length} requests; tasks, cancellation, sensors, groups, LCD pages, UTF-8, bounds)`);
}finally{server.close();rmSync(work,{recursive:true,force:true});}
