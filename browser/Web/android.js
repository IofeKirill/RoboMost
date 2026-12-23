import {Queue} from './ports.js';
const host=window.RoboHost, pending=new Map();
let number=0, active=null;
if(host)host.onmessage=e=>{
 const m=JSON.parse(e.data),item=pending.get(m.id);if(!item)return;
 pending.delete(m.id);
 if(m.error)item.reject(Error(m.error));else item.resolve(m.value)
};
export function native(op,args={}){
 if(!host)return Promise.reject(Error('Для этой операции нужен RoboMost для Android.'));
 return new Promise((resolve,reject)=>{
  const id=++number;
  pending.set(id,{resolve,reject});
  try{host.postMessage(JSON.stringify({id,op,lang:document.documentElement.lang,...args}))}catch(e){pending.delete(id);reject(e)}
 })
}
export async function chooseRobot(){
 const {name,token}=await native('scan');
 return Object.assign(new EventTarget(),{name,token,id:token})
}
window.rmBluetooth=m=>{
 if(!active||active.device.token!==m.token)return;
 if(m.lost){
  active.q.fail(Error(m.lost));
  active.device.dispatchEvent(new Event('gattserverdisconnected'))
 }else if(m.data)active.q.put(Uint8Array.from(atob(m.data),c=>c.charCodeAt(0)))
};
export async function withRobot(device,fn){
 if(active)throw Error('Дождись завершения предыдущей передачи.');
 const token=device.token,q=new Queue();active={device,q};
 try{
  const flags=await native('connect',{token});
  function channel(to){
   return {properties:{write:flags[to],notify:to==='ffe1'},q,
    writeValueWithResponse:buf=>native('write',{token,to,data:btoa(String.fromCharCode(...buf))})}
  }
  return await fn({getCharacteristic:async uuid=>{
   const to=uuid.slice(4,8);
   if(to==='ffe1'||to==='ffe3'&&flags.ffe3)return channel(to);
   throw Error('Нет характеристики записи.')
  }})
 }finally{active=null;await native('close',{token}).catch(()=>{})}
}
let saving=false;
async function saveLink(a){
 if(saving)return;
 saving=true;
 let started=false;
 try{
  const blob=await (await a.ownerDocument.defaultView.fetch(a.href)).blob();
  await native('file',{name:a.download,size:blob.size});started=true;
  for(let offset=0;offset<blob.size;offset+=49152){
   const b=new Uint8Array(await blob.slice(offset,offset+49152).arrayBuffer());
   await native('chunk',{data:btoa(String.fromCharCode(...b))})
  }
  window.rmToast('Файл сохранён')
 }catch(e){if(started)await native('discard').catch(()=>{});window.rmToast(e.message)}
 finally{saving=false}
}
export function attachDownloads(w){
 if(!host||w.__rmDownload)return;
 w.__rmDownload=true;
 const anchor=w.HTMLAnchorElement.prototype, original=anchor.click;
 const download=a=>a.download && (a.protocol==='blob:'||a.protocol==='data:');
 anchor.click=function(){if(download(this))saveLink(this);else original.call(this)};
 w.document.addEventListener('click',e=>{
  const a=e.target.closest?.('a[download]');
  if(a&&download(a)){e.preventDefault();saveLink(a)}
 },true)
}
