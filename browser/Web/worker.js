'use strict';
importScripts('python/pyodide.js');
// A worker executes one program only. Preload a clean interpreter while idle.
const prepared=(async()=>{
 const py=await loadPyodide({indexURL:new URL('python/',location.href).href});
 const runtime=await fetch('python/runtime.zip');if(!runtime.ok)throw Error('Нет среды моделирования');
 py.unpackArchive(await runtime.arrayBuffer(),'zip',{extractDir:'/sim'});
 return py;
})().catch(()=>null);
onmessage=async({data:{request,compiled,buffer}})=>{
 try{
 const header=new Int32Array(buffer,0,2),data=new Uint8Array(buffer,8);
 let deadline=0,seq=0;
 self.nap=ms=>{
   const t=performance.now();
   if(deadline<t-120)deadline=t;
   deadline+=ms;
   if(deadline>t+.7)Atomics.wait(header,0,0,deadline-t);
 };
 self.notify=s=>postMessage(JSON.parse(s));
 self.ask=s=>{
  const id=++seq;Atomics.store(header,0,0);
  postMessage({...JSON.parse(s),kind:'call',id});
  if(Atomics.wait(header,0,0,30000)==='timed-out')throw Error('Симулятор не ответил за 30 с.');
  return new TextDecoder().decode(data.slice(0,header[1]));
 };
 const py=await prepared;
 if(!py)throw Error('Не удалось подготовить Python.');
 if(request.plain&&request.controller==='SPIKE'){
   const spike=await fetch('python/lego-console.zip');
   if(!spike.ok)throw Error('Не удалось загрузить модули SPIKE');
   py.unpackArchive(await spike.arrayBuffer(),'zip',{extractDir:'/sim'});
 }
 py.globals.set('requestJson',JSON.stringify(request));
 // This bytecode never comes from a project, storage, import or server.
 if(compiled) {
   py.globals.set('_previousCode',compiled);
   py.runPython("import marshal; _code201=marshal.loads(bytes(_previousCode.to_py())); del _previousCode");
 } else {
   const proxy=py.runPython("import json,marshal; _src201=json.loads(requestJson)['program']['source'].lstrip(chr(65279)); _code201=compile(_src201,'/main.py','exec'); marshal.dumps(_code201)");
   const code=proxy.toJs();proxy.destroy();postMessage({kind:'compiled',code});
 }
 postMessage({kind:'ready'});
 await py.runPythonAsync(await (await fetch('bootstrap.py')).text());
 }catch(e){postMessage({kind:'error',text:e.message||String(e)})}
 finally{postMessage({kind:'done'})}
};
