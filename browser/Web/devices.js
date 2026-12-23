// Device grants stay with the browser. Discovery does not open ports or send commands.
const $=i=>document.getElementById(i);
export const phone=()=>/Android.+Mobile|iPhone|iPod|Windows Phone/i.test(navigator.userAgent)||navigator.userAgentData?.mobile===true||matchMedia('(pointer:coarse)').matches&&Math.min(screen.width,screen.height)<=600;
const verifiedNames=new WeakMap(),saved=new Map(),zm=b=>['E6','E7','M6'].includes(b);
const service='0000ffe0-0000-1000-8000-00805f9b34fb';
const key=b=>zm(b)?'zm':b;
let db;
function volume(value){
 db??=new Promise((resolve,reject)=>{
  const r=indexedDB.open('RoboMostDeviceGrants',1);
  r.onupgradeneeded=()=>r.result.createObjectStore('volumes');
  r.onerror=()=>reject(r.error);r.onsuccess=()=>resolve(r.result)
 });
 return db.then(d=>new Promise((resolve,reject)=>{
  const t=d.transaction('volumes',value===undefined?'readonly':'readwrite'),s=t.objectStore('volumes');
  const r=value===undefined?s.get('zm'):value?s.put(value,'zm'):s.delete('zm');
  t.oncomplete=()=>resolve(r.result);t.onabort=()=>reject(t.error)
 })).catch(()=>null)
}
function type(b,m){
 if(zm(b)&&m==='usb')return 'disk';
 if(m==='ble')return 'bluetooth';
 if(m==='hid')return 'hid';
 if(b==='NXT'&&m==='usb')return 'usb';
 return 'serial'
}
function filter(b,m,pb){
 if(m==='bt')return [{bluetoothServiceClassId:'00001101-0000-1000-8000-00805f9b34fb'}];
 if(m==='legacy')return [];
 if(b==='SPIKE')return (pb?[9,13,16]:[9]).map(usbProductId=>({usbVendorId:0x0694,usbProductId}));
 if(b==='IQ2')return [{usbVendorId:0x2888,usbProductId:0x0200}];
 if(b==='NXT'||b==='EV3')return [{vendorId:0x0694,productId:b==='NXT'?2:5}];
 return []
}
export function identify(d){
 const name=d?.name||'';
 if(/(?:^|[^A-Z0-9])(?:H[-_ ]?RCU|RCU[-_ ]?H)(?![A-Z0-9])/i.test(name))throw Error('Контроллер H-RCU не поддерживается.');
 return /(?:^|[^a-z0-9])(E6|M6|E7)(?=V\d|[-_ ]?RCU|[^a-z0-9]|$)/i.exec(name)?.[1]?.toUpperCase()
}
export function label(d,m,i=0){
 const info=d.getInfo?.()||{};
 const id=[info.usbVendorId,info.usbProductId].filter(n=>n!=null).map(n=>n.toString(16).padStart(4,'0')).join(' / ');
 return verifiedNames.get(d)||d.productName||d.name||(m==='bt'?'Bluetooth · устройство '+(i+1):m==='legacy'?'Последовательный порт '+(i+1):id?'USB · '+id:'USB · устройство '+(i+1))
}
export function knownPort(b,m,device){
 const entry=saved.get(key(b));return !!entry&&entry.method===m&&entry.device===device
}
export function preferred(b){
 const v=saved.get(key(b));return v?.method||localStorage.getItem('rm.method.'+key(b))
}
export function showSelection(b){
 const rec=saved.get(key(b)),button=$('connect');
 button.classList.toggle('selected',!!rec);
 button.querySelector('span').textContent=rec?(zm(b)&&!rec.model?'USB-диск':(rec.method.startsWith('b')||rec.method==='legacy'?'Bluetooth':'USB')+' · '+(rec.model||b)):'Подключить';
 button.title=rec?'Выбрано устройство — '+label(rec.device,rec.method)+'. Изменить подключение':'Подключить'
}
export function remember(b,m,device,model){
 const k=key(b);
 if((m==='bt'||m==='legacy')&&model)verifiedNames.set(device,model);
 saved.set(k,{method:m,device,model});
 localStorage.setItem('rm.method.'+k,m);
 if(device.id&&m==='ble')localStorage.setItem('rm.ble.'+k,device.id);
 if(type(b,m)==='disk')volume(device);
 showSelection(b)
}
export async function forget(b){
 const k=key(b);saved.delete(k);
 localStorage.removeItem('rm.ble.'+k);localStorage.removeItem('rm.method.'+k);
 if(zm(b))await volume(null);
 showSelection(b)
}
export async function discover(b,m,pb){
 const t=type(b,m),rec=saved.get(key(b)),old=rec?.method===m?rec.device:null;
 const api=navigator[t],filters=filter(b,m,pb);
 if(t==='disk'){
  const d=old||await volume();
  if(d&&await d.queryPermission?.({mode:'readwrite'})!=='denied')return [d];
  return []
 }
 let rows=[];
 try{rows=await (t==='serial'?api?.getPorts?.():api?.getDevices?.())||[]}catch{}
 if(old&&!rows.includes(old)&&(!api?.getDevices&&!api?.getPorts||t==='bluetooth'))rows.unshift(old);
 const id=localStorage.getItem('rm.ble.'+key(b));
 const result=rows.filter(d=>{
  if(t==='bluetooth')return d===old||!!id&&id===d.id||zm(b)&&/^(E6|M6|E7)/i.test(d.name||'');
  const info=t==='serial'?d.getInfo?.()||{}:d;
  if(m==='bt')return d===old&&(info.bluetoothServiceClassId===0x1101||String(info.bluetoothServiceClassId).toLowerCase()===filters[0].bluetoothServiceClassId);
  if(filters.length)return filters.some(filter=>Object.entries(filter).every(([k,v])=>info[k]===v));
  if(m==='legacy')return d===old&&!info.usbVendorId;
  return d===old||[0x2341,0x2a03,0x1a86,0x0403,0x10c4].includes(info.usbVendorId)
 });
 return [...new Set(result)].sort((a,c)=>Number(c===old)-Number(a===old))
}
export async function chooseDevice(b,m,pb,existing){
 const t=type(b,m),api=navigator[t],filters=filter(b,m,pb);
 if(existing){
  if(t==='disk'&&existing.requestPermission&&(await existing.requestPermission({mode:'readwrite'}))!=='granted')throw Error('Нет доступа к папке. Выбери диск заново.');
  return existing
 }
 if(t==='disk'){
  if(!window.showDirectoryPicker)throw Error('Выбор папки недоступен. Используй Chrome или Edge на компьютере.');
  return window.showDirectoryPicker({id:'robot-drive',mode:'readwrite'})
 }
 if(!api)throw Error('Этот способ подключения недоступен в браузере. Попробуй Chrome или Edge на компьютере.');
 if(t==='serial'){
  const port=await api.requestPort(filters.length?{filters}:{});
  if(m==='bt'&&!['4353','00001101-0000-1000-8000-00805f9b34fb'].includes(String(port.getInfo?.().bluetoothServiceClassId).toLowerCase()))throw Error('Браузер не подтвердил Bluetooth. Проверь сопряжение блока.'+(phone()?'':' Для старых адаптеров выбери порт вручную.'));
  if(m==='legacy'&&port.getInfo?.().usbVendorId)throw Error('Выбран USB-порт. Выбери исходящий порт Bluetooth своего блока.');
  return port
 }
 if(t==='hid')return (await api.requestDevice({filters}))[0];
 if(t==='usb')return api.requestDevice({filters});
 const uuid=zm(b)?service:pb?'c5f50001-8280-46da-89f4-6d8051e4aeef':'0000fd02-0000-1000-8000-00805f9b34fb';
 const options=[{services:[uuid]}];
 if(zm(b))for(const namePrefix of ['E6','M6','E7','ZMROBO'])options.push({namePrefix});
 return api.requestDevice({filters:options,optionalServices:[uuid,'device_information']})
}
export function watch(refresh){
 const controller=new AbortController();
 for(const t of ['serial','hid','usb']){
  for(const name of ['connect','disconnect'])navigator[t]?.addEventListener?.(name,e=>{
   if(name==='disconnect')for(const [k,v] of saved)if(v.device===(e.device||e.target)){saved.delete(k);if(!$('work').hidden&&key($('meta').textContent.split(' ')[0])===k)showSelection(k)}
   refresh()
  },{signal:controller.signal})
 }
 return ()=>controller.abort()
}
