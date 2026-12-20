module.exports=async (p,sleep,url)=>{

await p.addInitScript(()=>{
 window.drive={};
 window.showDirectoryPicker=async()=>({name:'Test ZM',getFileHandle:async(name,options)=>{
   if(!options?.create&&!(name in window.drive))throw new DOMException('missing','NotFoundError');
   return {name,getFile:async()=>new Blob([window.drive[name]]),createWritable:async()=>({write:async data=>window.drive[name]=data,close:async()=>{}})}
 }});
});
await p.goto(url);await sleep(250);
for (let name of ['E6-Grid.robomost','E6-M1-M3.zmblocks','E6-Drive.rmdiagram']){
 await p.setInputFiles('#file','Examples/'+name);
 await p.waitForFunction(()=>!document.querySelector('#run').disabled);await sleep(220);
 if(name.includes('Grid'))await p.keyboard.press('F6');else await p.click('#uploadRobot');
 await p.waitForSelector('#hardware');
 
 await p.waitForFunction(()=>!document.querySelector('#prepareSend').disabled,null,{timeout:60000});
 if(await p.isVisible('#toFolder'))await p.click('#toFolder');
 await p.waitForFunction(()=>!document.querySelector('#sendClose').disabled,null,{timeout:35000});
 const state=await p.innerText('#sendStatus');console.log(name,state);
 if(!state.includes('проверены'))throw Error(state);
 await p.click('#sendClose');await p.waitForSelector('#hardware',{state:'hidden'});await p.click('#home');await sleep(160)
}
const written=await p.evaluate(()=>Object.fromEntries(Object.entries(drive).map(([k,v])=>[k,new TextDecoder().decode(v)])));
if(Object.keys(written).length!==3||Object.values(written).some(s=>!s.includes('motor')))throw Error('wrong bytes');
console.log(Object.entries(written).map(([n,s])=>[n,s.length]));
console.log(await p.evaluate(async()=>{
 const resp=await fetch('/api/compile',{headers:{'X-RoboMost':'browser'}});const {key}=await resp.json();const results=[];
 for(const obj of [{controller:'E6',kind:'c',program:''},{controller:'E7',kind:'cpp',program:'x'},{controller:'M6',kind:'diagram',program:'{"controller":"E7"}'},{controller:'NXT',kind:'python',program:'abc'}]){
 const r=await fetch('/api/compile',{method:'POST',headers:{'Content-Type':'application/json','X-RoboMost':key},body:JSON.stringify({...obj,action:'upload'})});results.push(r.status)
 }
 const r=await fetch('/api/compile',{method:'POST',headers:{'Content-Type':'application/json','X-RoboMost':'invalid'},body:'{}'});results.push(r.status);
 if(results.join()!=='400,400,400,400,403')throw Error('wrong response '+results);return results;
}))

};
