'use strict';
importScripts('python/pyodide.js');
onmessage=async({data:{request,buffer}})=>{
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
 const py=await loadPyodide({indexURL:new URL('python/',location.href).href});
 const runtime=await fetch('python/runtime.zip');if(!runtime.ok)throw Error('Нет среды моделирования');
 py.unpackArchive(await runtime.arrayBuffer(),'zip',{extractDir:'/sim'});
 py.globals.set('requestJson',JSON.stringify(request));
 postMessage({kind:'ready'});
 await py.runPythonAsync(await (await fetch('bootstrap.py')).text());
 }catch(e){postMessage({kind:'error',text:e.message||String(e)})}
 finally{postMessage({kind:'done'})}
};
