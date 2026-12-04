'use strict';
const {spawn}=require('node:child_process'),{createInterface}=require('node:readline'),path=require('node:path');
// One interpreter per participant. The scene coordinates their waits; worker
// completion and failure stop that participant without cancelling its peer.
function workerPool({specs,python,workingDirectory,emit,nextCallId,spawnProcess=spawn}){
 const processes=new Map(),pending=new Map();let sequence=0,stopped=false;
 const output=(id,m)=>{if(!stopped)emit({...m,...(id?{robotId:id}:{})});};
 function finish(id,proc,code,stderr){if(processes.get(id)!==proc)return;processes.delete(id);for(const [key,p]of pending)if(p.proc===proc){clearTimeout(p.timer);pending.delete(key);}if(stderr)output(id,{kind:'error',text:stderr});else if(code&&code!==1)output(id,{kind:'error',text:'Python завершился с кодом '+code});output(id,{kind:'robotFinished'});if(!processes.size)output(null,{kind:'finished'});}
 output(null,{kind:'started',robotIds:specs.map(s=>s.id)});
 for(const spec of specs){
  const [exe,args]=python(),proc=spawnProcess(exe,args,{cwd:workingDirectory||path.dirname(spec.program.filename),windowsHide:true,shell:false,stdio:'pipe'});processes.set(spec.id,proc);let stderr='';const lines=createInterface({input:proc.stdout});
  lines.on('line',line=>{if(stopped||processes.get(spec.id)!==proc||line.length>500000)return;let m;try{m=JSON.parse(line);}catch{return;}
   if(m.kind==='call'){
    if([...pending.values()].some(p=>p.proc===proc)){output(spec.id,{kind:'error',text:'Ошибка обмена с Python.'});proc.kill();return;}
    const id=nextCallId?nextCallId():++sequence,timer=setTimeout(()=>{output(spec.id,{kind:'error',text:'3D-сцена (beta) не отвечает. Повтори запуск.'});proc.kill();},30000+(m.op==='advance'?Math.max(0,Math.min(3600,Number(m.args?.[0])||0))*1000:0));timer.unref?.();pending.set(id,{id,robotId:spec.id,proc,timer});output(spec.id,{...m,id});
   }else if(['log','error','variables','display','buttonWait'].includes(m.kind))output(spec.id,m);
  });
  proc.stderr.setEncoding('utf8').on('data',s=>{stderr=(stderr+s).slice(-6000);});proc.stdin.on('error',()=>{});proc.on('error',e=>output(spec.id,{kind:'error',text:'Не удалось запустить Python: '+e.message}));proc.on('close',code=>{lines.close();finish(spec.id,proc,code,stderr);});
  proc.stdin.write(JSON.stringify({scene:{},program:spec.program,robot:spec.robot,rate:1})+'\n');
 }
 return {reply(msg){const p=pending.get(msg.id);if(!p||p.robotId!==msg.robotId||processes.get(p.robotId)!==p.proc)return false;const reply=typeof msg.error==='string'?{error:msg.error.slice(0,2000)}:{result:msg.result??null};if(Buffer.byteLength(JSON.stringify(reply))>50000){p.proc.kill();return false;}pending.delete(p.id);clearTimeout(p.timer);p.proc.stdin.write(JSON.stringify(reply)+'\n');return true;},stop(){stopped=true;for(const p of pending.values())clearTimeout(p.timer);pending.clear();for(const proc of processes.values()){proc.stdin.destroy();proc.kill();setTimeout(()=>{if(proc.exitCode===null)proc.kill('SIGKILL');},1000).unref?.();}processes.clear();},get running(){return processes.size>0;}};
}
exports.workerPool=workerPool;
