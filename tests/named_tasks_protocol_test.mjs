// Exercise actual student syntax, its frontend, launcher and real TCP runtime.
import {createServer} from 'node:net';
import {spawn, spawnSync} from 'node:child_process';
import {mkdtempSync, readFileSync, writeFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join, dirname, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';

const root=resolve(dirname(fileURLToPath(import.meta.url)),'..');
const frontend=process.argv[2];
assert(frontend,'Pass the task_syntax_tests executable');
const work=mkdtempSync(join(tmpdir(),'robomost-named-tasks-'));
const student=join(work,'student.cpp'),prepared=join(work,'prepared.cpp'),wrapper=join(work,'wrapper.cpp');
const exe=join(work,process.platform==='win32'?'student.exe':'student');
writeFileSync(student,`#include "ev3.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <thread>
SharedValue<int> count{0};
std::atomic<bool> entered{false};
task CPU(){while(true) count=count.Get()+1;}
task Sleeping(){entered=true;Wait(600000);}
task Blocked(){entered=true;ReadTouch(S1);}
task Failure(){throw std::runtime_error("background exploded");}
task Leaving(){struct Cleanup{~Cleanup(){Print("EXIT_CLEAN");}}cleanup;entered=true;while(true){}}
int main(){
 const std::string mode=std::getenv("NAMED_SCENARIO");
 if(mode=="failure"){startTask(Failure);std::this_thread::sleep_for(std::chrono::milliseconds(50));return 0;}
 if(mode=="exit"){startTask(Leaving);while(!entered)std::this_thread::yield();return 0;}
 if(mode=="disconnect"){startTask(Blocked);while(true)Wait(10);}
 startTask(CPU);while(count.Get()<100)std::this_thread::yield();
 startTask(CPU);stopTask(CPU);int stopped=count.Get();
 std::this_thread::sleep_for(std::chrono::milliseconds(10));if(count.Get()!=stopped)return 11;
 startTask(CPU);while(count.Get()==stopped)std::this_thread::yield();stopTask(CPU);
 startTask(Sleeping);while(!entered)std::this_thread::yield();
 std::this_thread::sleep_for(std::chrono::milliseconds(30));
 auto begin=std::chrono::steady_clock::now();stopTask(Sleeping);
 if(std::chrono::steady_clock::now()-begin>std::chrono::milliseconds(500))return 12;
 entered=false;startTask(Blocked);while(!entered)std::this_thread::yield();
 std::this_thread::sleep_for(std::chrono::milliseconds(100));begin=std::chrono::steady_clock::now();
 stopTask(Blocked);if(std::chrono::steady_clock::now()-begin>std::chrono::milliseconds(500))return 13;
 Watch("reconnected",42);Print("NAMED_OK");return 0;
}
`);
const transform=spawnSync(frontend,['--prepare',student,prepared],{encoding:'utf8'});
assert.equal(transform.status,0,transform.stderr);
writeFileSync(wrapper,'#include "ev3.h"\n#define main ev3_user_main\n'+readFileSync(prepared,'utf8')+'\n#undef main\n');
const compiler=process.env.CXX||'g++';
const build=spawnSync(compiler,['-std=c++17','-pthread','-I'+join(root,'runtime'),wrapper,
 ...['runtime.cpp','launcher.cpp','screen.cpp','screen_api.cpp','extra_api.cpp','device_config.cpp','sensor_api.cpp'].map(f=>join(root,'runtime',f)),
 '-o',exe,...(process.platform==='win32'?['-lws2_32','-lwinmm']:[])],{encoding:'utf8'});
assert.equal(build.status,0,build.stderr);
let scenario='',handshakes=0;
const sockets=new Set(),operations=[];
const server=createServer(socket=>{
 sockets.add(socket);socket.on('close',()=>sockets.delete(socket));socket.on('error',()=>{});
 let pending='',authenticated=false;
 socket.on('data',data=>{
  pending+=data;
  for(;;){const end=pending.indexOf('\n');if(end<0)break;const raw=pending.slice(0,end);pending=pending.slice(end+1);
   if(!authenticated){assert.equal(raw,'HELLO\ttest-token\t2');authenticated=true;++handshakes;socket.write('OK\n');continue;}
   const [op,...args]=raw.split('\t');operations.push([op,...args.map(decodeURIComponent)]);
   if(op==='touch') {if(scenario==='disconnect')setTimeout(()=>socket.destroy(),30);continue;}
   socket.write('OK\t'+encodeURIComponent(op==='time'?String(Date.now()):'')+'\n');
  }
 });
});
await new Promise(done=>server.listen(0,'127.0.0.1',done));
async function run(mode){
 scenario=mode;
 const child=spawn(exe,[],{env:{...process.env,NAMED_SCENARIO:mode,EV3STUDIO_PORT:String(server.address().port),EV3STUDIO_TOKEN:'test-token',EV3STUDIO_ROBOT:'2'}});
 let stdout='',stderr='';child.stdout.on('data',d=>stdout+=d);child.stderr.on('data',d=>stderr+=d);
 const timeout=setTimeout(()=>child.kill(),8000);
 const code=await new Promise((done,reject)=>{child.on('error',reject);child.on('close',done);});clearTimeout(timeout);
 for(const socket of sockets)socket.destroy();
 return {code,stdout,stderr};
}
try{
 const normal=await run('normal');assert.equal(normal.code,0,normal.stderr);assert.match(normal.stdout,/NAMED_OK/);
 assert(handshakes>=2,'cancelled blocking request reconnects before another request');
 assert(operations.some(row=>row[0]==='watch'&&row[1]==='reconnected'&&row[2]==='42'));
 const exit=await run('exit');assert.equal(exit.code,0,exit.stderr);assert.match(exit.stdout,/EXIT_CLEAN/,'main return joins and unwinds background CPU task');
 const failure=await run('failure');assert.equal(failure.code,1);assert.match(failure.stderr,/background exploded/,'unobserved failure reaches launcher');
 const disconnect=await run('disconnect');assert.equal(disconnect.code,1);assert.match(disconnect.stderr,/Simulator did not respond|Connection to simulator lost/);
 console.log('Named student tasks: transformed CPU loops, restart, long Wait cancellation, blocked TCP cancellation/reconnect, main cleanup, background failure and simulator disconnect passed');
}finally{for(const socket of sockets)socket.destroy();server.close();rmSync(work,{recursive:true,force:true});}
