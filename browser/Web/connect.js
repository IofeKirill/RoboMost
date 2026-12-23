import {cat,check} from './ports.js';
import {brain} from './bricks.js';
import {spike} from './spike.js';
import {arduino} from './arduino.js';
import {iqProject,vex} from './vex.js';
const $=id=>document.getElementById(id);
function prepare(data,signal){
 return new Promise((resolve,reject)=>{
  const w=new Worker('usb-worker.js');
  const end=(err,result)=>{clearTimeout(timer);w.terminate();if(err)reject(new Error(err));else resolve(result)};
  const timer=setTimeout(()=>end('Истекло время проверки кода.'),60000);
  w.onmessage=e=>end(e.data.error,e.data);w.onerror=e=>end(e.message||'Ошибка проверки кода');
  signal?.addEventListener('abort',()=>end('Отменено.'),{once:true});w.postMessage(data)
 })
}
function safeName(name){
 const s=name.replace(/[^а-яА-ЯёЁa-zA-Z0-9_]+/g,'_').replace(/^_+|_+$/g,'').slice(0,42)||'program';
 return (/^(?:\d|(?:main|boot|gyro_lib|CON|PRN|AUX|NUL|COM\d|LPT\d)$)/i.test(s)?'rm_':'')+s+'.py'
}
async function write(handle,body){
 const stream=await handle.createWritable();
 try{await stream.write(body);await stream.close()}catch(e){try{await stream.abort()}catch{}throw e}
 const read=new Uint8Array(await (await handle.getFile()).arrayBuffer());
 if(read.length!==body.length||!read.every((x,i)=>x===body[i]))throw Error('Проверка записи не пройдена. Проверь USB-диск.')
}
async function existing(dir,name){
 try{return await dir.getFileHandle(name)}catch(e){if(e.name!=='NotFoundError')throw e;return null}
}
function baseName(name){
 const ru='абвгдеёжзийклмнопрстуфхцчшщъыьэюя',latin='a b v g d e yo zh z i y k l m n o p r s t u f kh ts ch sh shch _ y _ e yu ya'.split(' ');
 const stem=name.replace(/[а-яё]/gi,l=>latin[ru.indexOf(l.toLowerCase())]).replace(/[^a-zA-Z0-9]+/g,'_').replace(/^_+|_+$/g,'').slice(0,30)||'Program';
 return safeName(stem).slice(0,-3)
}
export function languageFor({controller:b,source,kind,language}){
 if(b==='SPIKE')return /\b(?:from|import)\s+pybricks\b/.test(source)?'mpy':'python';
 if(!['diagram','blocks'].includes(kind))return kind;
 if(b==='NXT')return 'nxc';
 if(/^\s*#\s*(include|define)\b|^\s*(int|void)\s+(main|task1)\s*\(/m.test(source))return language==='c'?'c':'cpp';
 if(/^\s*(from|import)\s+/m.test(source))return 'python';
 if(['basic','cpp','c','python'].includes(language))return language;
 if(b==='EV3')return /\b(Program|Motor|Sensor|LCD)\./i.test(source)?'basic':'cpp';
 return b.startsWith('IQ')?'cpp':'python'
}
export async function build({controller,source,name,enhanced},language,slot,signal){
 const stem=baseName(name),zm=['M6','E6','E7'].includes(controller);
 check(source.trim(),'Добавь команды в программу.');
 check(cat(source).length<=262144,'Для загрузки нужна программа до 256 КиБ.');
 if(language==='python'&&(zm||controller==='SPIKE'||controller==='IQ2')){
  const result=await prepare({name:zm?safeName(name):stem+'.py',code:source,plain:!zm},signal);
  return {kind:'py',body:cat(result.code),gyro:zm&&result.gyro,filename:result.filename,stem,slot}
 }
 const url=location.pathname.startsWith('/robomost/web/')?'/robomost/web/compile':'/api/compile';
 const config=await fetch(url,{headers:{'X-RoboMost':'browser'},cache:'no-store',signal});
 check(config.ok,'Служба сборки недоступна. Проверь запуск сайта.');
 const {key}=await config.json();
 const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json','X-RoboMost':key},body:JSON.stringify({controller,language,source,enhanced,slot:controller.startsWith('IQ')?slot:1}),signal});
 const obj=await r.json().catch(()=>({}));check(r.ok&&obj.bytes,obj.error||'Сервис сборки не вернул программу.');
 const body=Uint8Array.from(atob(obj.bytes),c=>c.charCodeAt(0));
 const hash=Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',body)),b=>b.toString(16).padStart(2,'0')).join('');
 check(hash===obj.sha256&&body.length,'При передаче с сервера изменилось содержимое файла.');
 if(zm)binary(body,controller);
 if(controller==='IQ1')return {kind:'iqcpp',body:iqProject(source,slot),filename:stem+'.iqcpp',stem,slot};
 const allowed=zm?['bin']:controller==='NXT'?['rxe']:controller==='EV3'?['elf','rbf']:controller==='SPIKE'?['mpy']:controller==='IQ2'?['vex']:['avr'];
 check(allowed.includes(obj.kind),'Формат сборки не подходит для контроллера.');
 return {kind:obj.kind,body,stem,slot,projectName:name,filename:stem+'.'+(['avr','vex'].includes(obj.kind)?'bin':obj.kind)}
}
async function disk(a,folder,b,progress,selected){
 const ext='.'+a.kind;
 if(a.kind==='bin')binary(a.body,b);
 let dir,handle;
 if(folder)dir=selected;
 else{
  handle=await window.showSaveFilePicker({id:'robot-file',suggestedName:a.filename,types:[{description:b,accept:{[a.kind==='bin'?'application/octet-stream':'text/plain']:[ext]}}]});
  check(handle.name.toLowerCase().endsWith(ext)&&/^[a-zA-Z_][a-zA-Z0-9_]*\.(py|bin)$/i.test(handle.name)&&!/^(main|boot|gyro_lib)\./i.test(handle.name),'Укажи новое имя латиницей с расширением '+ext+'.')
 }
 const files=[];
 if(a.gyro){
  check(dir,'Для gyro_lib выбери папку на диске робота.');
  const lib=await fetch('python/gyro_lib.py');check(lib.ok,'Не найдена библиотека гироскопа.');
  files.push({file:'gyro_lib.py',body:new Uint8Array(await lib.arrayBuffer())})
 }
 files.push({file:handle?.name||a.filename,body:a.body});
 for(const j of files)j.old=handle||await existing(dir,j.file);
 const label=files.map(j=>j.file+(j.old&&dir?' (замена)':'')).join(', ');
 if(!confirm('Записать на '+(dir?.name||'выбранный диск')+' для '+b+'?\n'+label+'\n'+(!identify(dir)?'Модель по папке не определена. Проверь, что это диск '+b+'.':'Проверь, что выбран диск робота.')))throw new DOMException('Отменено','AbortError');
 let n=0;
 for(const j of files){
  progress(n,files.length,'Запись и проверка '+j.file);
  await write(j.old||await dir.getFileHandle(j.file,{create:true}),j.body);
  progress(++n,files.length,'Проверка записи')
 }
 return 'Файлы записаны и проверены на выбранном диске.\n'+label+'\nБезопасно извлеки диск и запусти программу на контроллере.'
}
function saveAs(a){
 const href=URL.createObjectURL(new Blob([a.body],{type:'application/octet-stream'}));
 const link=document.createElement('a');link.download=a.filename;link.href=href;link.click();setTimeout(()=>URL.revokeObjectURL(href),30000)
}
import {phone as isPhone,chooseDevice,knownPort,discover,identify,remember,forget,preferred,watch,label} from './devices.js';
import {connectZm,sendZm,binary} from './zm-ble.js';
export function uploadDialog(data,connectOnly=false,onTarget){
 const b=data.controller,lang=languageFor(data),zm=['E6','E7','M6'].includes(b),avr=['UNO','NANO','MEGA'].includes(b),pb=lang==='mpy',iq1=b==='IQ1';
 const dialog=$('hardware'),meter=$('transfer'),method=$('method'),slot=$('slot'),close=$('sendClose');
 const buildBtn=$('prepareSend'),send=$('sendRobot'),single=$('toFile'),folder=$('toFolder'),file=$('downloadHex'),list=$('found');
 let output,job,locked=false,scan=0,devices=[];
 const status=(s,error=false)=>{$('sendStatus').textContent=s;$('sendStatus').classList.toggle('bad',error)};
 const progress=(n,total,s)=>{meter.hidden=false;meter.value=n/total;status(s+' · '+Math.floor(meter.value*100)+' %')};
 const choices=zm?{usb:'USB-диск',ble:'Bluetooth'}:({EV3:{hid:'USB · EV3',bt:'Bluetooth',legacy:'Bluetooth · выбрать COM-порт вручную'},NXT:{usb:'USB · NXT',bt:'Bluetooth',legacy:'Bluetooth · выбрать COM-порт вручную'},SPIKE:{usb:'USB · '+(pb?'Pybricks':'SPIKE App 3'),ble:'Bluetooth · '+(pb?'Pybricks':'SPIKE App 3')},NANO:{usb:'USB · ATmega328P',old:'USB · старый загрузчик'}})[b]||{usb:'USB'};
 const phone=isPhone();
 if(phone)for(const m of Object.keys(choices))if(m!=='ble'&&!(m==='bt'&&navigator.serial))delete choices[m];
 const exportOnly=phone&&!iq1&&!Object.keys(choices).length;
 method.replaceChildren(...Object.entries(choices).map(([v,t])=>new Option(t,v)));
 if(Object.hasOwn(choices,preferred(b)))method.value=preferred(b);
 $('methodRow').hidden=exportOnly||iq1||!phone&&Object.keys(choices).length===1;
 $('slotRow').hidden=connectOnly||!(b==='SPIKE'&&!pb||b.startsWith('IQ'));
 slot.replaceChildren(...Array.from({length:iq1?4:b==='IQ2'?8:20},(_,i)=>new Option(String(i+(b==='SPIKE'?0:1)),String(i+(b==='SPIKE'?0:1)))));
 $('sendTitle').textContent=connectOnly?'Подключить':iq1?'Экспорт в VEXcode IQ':'Загрузить на робота';
 $('sendName').textContent=b+' · '+data.name;
 $('scanRow').hidden=iq1||exportOnly;
 const info=()=>{
  if(exportOnly){$('sendInfo').textContent='Для '+b+' на этом телефоне нет доступного способа передачи. Скачай проект через «Проект → Скачать» и открой его на компьютере.';return}
  $('sendInfo').textContent=zm?(method.value==='ble'?'Включи Bluetooth на блоке. При запросе подтверди подключение на самом роботе.':'Выбери диск ZMROBO или папку программ. При повторном подключении проверь название диска.'):
   avr?'Выбери порт '+b+'. Запись заменит скетч. После сброса он запустится автоматически. Отключи питание приводов.':
   method.value==='bt'?'Сначала выполни сопряжение с '+b+' в настройках Bluetooth. Затем выбери свой блок в окне браузера. Браузер называет канал Bluetooth последовательным портом.':
   method.value==='legacy'?'Выбирай только исходящий COM-порт, назначенный Windows твоему '+b+'. Номер можно посмотреть в дополнительных параметрах Bluetooth.':
   b==='EV3'?'Подключи EV3 кабелем USB. Останови текущую программу на блоке.':
   b==='NXT'?'Выбери блок NXT. Если USB недоступен в браузере, подключись по Bluetooth.':
   b==='SPIKE'?(pb?'Pybricks · останови программу и выбери ячейку на хабе.':'Для SPIKE Prime нужна прошивка SPIKE App 3. Останови программу перед записью.'):
   iq1?'Скачай .iqcpp и открой его в браузерном VEXcode IQ. Передача на IQ1 выполняется там.':
   'Подключи блок IQ2 по USB и выбери порт Communications. Останови текущую программу.'+(lang==='python'?' На блоке нужна среда Python.':'')
 };
 const controls=()=>{
  const ready=!!output||connectOnly,disk=zm&&method.value==='usb',known=!!devices[+list.value];
  send.hidden=!ready||iq1||disk||exportOnly;folder.hidden=!ready||!disk||!window.showDirectoryPicker&&!known;
  single.hidden=connectOnly||!output||!disk||!window.showSaveFilePicker||!!output.gyro;
  if(output)single.textContent='Выбрать файл .'+output.kind+' на диске…';
  send.textContent=connectOnly?'Подключить':known?'Загрузить':'Выбрать и загрузить';
  folder.textContent=connectOnly?'Подключить':known?'Загрузить':'Выбрать USB-диск';
  $('forget').hidden=!devices.length;
  if(ready&&disk&&folder.hidden&&single.hidden)status('Для прямой записи открой эту страницу в Chrome или Edge на компьютере.',true)
 };
 const refresh=async()=>{
  if(iq1||exportOnly)return;
  info();const seq=++scan;
  devices=[];list.replaceChildren(new Option('Поиск устройств…','-1'));controls();
  const found=await discover(b,method.value,pb);
  if(scan!==seq||!dialog.open)return;
  devices=found;
  list.replaceChildren(...found.map((d,i)=>new Option((found.length>1?(i+1)+'. ':'')+label(d,method.value,i),i)),new Option(found.length?'Выбрать другое устройство…':'Выбрать устройство в браузере…',-1));
  if(found.length>1||['bt','legacy'].includes(method.value)&&!found.some(d=>knownPort(b,method.value,d)))list.value='-1';
  controls()
 };
 const unwatch=watch(()=>{if(!locked)refresh()});
 method.onchange=refresh;list.onchange=controls;$('find').onclick=refresh;
 $('forget').onclick=async()=>{await forget(b);await refresh();list.value='-1';controls();status('Выбор сброшен. Разрешениями управляет браузер.')};
 const lock=(busy,writing=false)=>{
  locked=busy;
  for(const x of [slot,buildBtn,send,single,folder,file])x.disabled=busy;
  for(const x of [method,list,$('find'),$('forget'),close])x.disabled=writing;
  dialog.oncancel=writing?e=>e.preventDefault():()=>job?.abort()
 };
 const failure=e=>{
  meter.hidden=true;buildBtn.hidden=!!output||connectOnly;
  const reason=e.name==='NetworkError'?'Не удалось подключиться. Закрой программы, занявшие порт, и проверь устройство.':e.message;
  status(e.name==='AbortError'?'Выбор отменён.':e.name==='NotFoundError'?'Устройство или папка недоступны. Выбери устройство заново.':e.name==='NotAllowedError'||e.name==='SecurityError'?'Браузер ограничил доступ. Проверь разрешения для сайта.':reason||String(e),true)
 };
 close.onclick=()=>{job?.abort();dialog.close()};
 dialog.onclose=()=>{unwatch();job?.abort();scan++};
 async function prepareNow(){
  output=null;buildBtn.hidden=true;file.hidden=true;$('vexLink').hidden=true;controls();
  lock(true);meter.removeAttribute('value');meter.hidden=false;status('Проверка программы и подготовка файлов…');
  const controller=job=new AbortController();
  try{
   const a=await build(data,lang,+slot.value,controller.signal);if(controller.signal.aborted||!dialog.open)return;
   output=a;meter.hidden=true;
   status((iq1||exportOnly?'Готово к экспорту · ':'Готово к передаче · ')+a.filename+' · '+a.body.length.toLocaleString('ru')+' Б'+(a.gyro?'\nВместе с программой будет записана gyro_lib.py.':''));
   if(zm&&method.value==='ble')$('sendInfo').textContent='Bluetooth · '+b+' · '+a.filename+(a.gyro?' и gyro_lib.py':'')+'. Загрузка остановит программу и заменит одноимённые файлы.';
   file.hidden=a.gyro||['elf','mpy','vex','avr'].includes(a.kind);file.textContent='Скачать '+a.filename;
   file.classList.toggle('primary',iq1);$('vexLink').hidden=!iq1;controls()
  }catch(e){if(!controller.signal.aborted)failure(e)}finally{if(!controller.signal.aborted)lock(false)}
 }
 slot.onchange=buildBtn.onclick=prepareNow;
 file.onclick=()=>saveAs(output);
 const run=fn=>async()=>{
  if(locked||!connectOnly&&!output)return;
  lock(true,true);status('Подключение…');meter.hidden=true;
  try{
   const text=await fn();if(!text||!dialog.open)return;
   meter.hidden=connectOnly;meter.value=1;status(text)
  }catch(e){failure(e)}finally{lock(false)}
 };
 async function target(model,device,m){
  if(!model||model===b)return true;
  remember(b,m,device,model);
  const updated=await onTarget(model);
  if(!updated){status('Выбран '+model+'. В редакторе остался '+b+'. Передача отменена.',true);return false}
  dialog.close();
  if(!connectOnly)dialog.addEventListener('close',()=>uploadDialog(updated,false,onTarget),{once:true});
  return false
 }
 send.onclick=folder.onclick=run(async()=>{
  const m=method.value,device=await chooseDevice(b,m,pb,devices[+list.value]);
  check(device,'Устройство не выбрано.');
  const finishSelection=(model)=>{
   remember(b,m,device,model);
   if(connectOnly){dialog.close();return true}
   return false
  };
  if(zm){
   const hint=identify(device);
   if(m==='ble')return connectZm(device,status,async(model,channel)=>{
    if(!await target(model,device,m)||finishSelection(model))return;
    return sendZm(channel,output,model,progress)
   });
   if(!await target(hint,device,m)||finishSelection(hint))return;
   return disk(output,true,b,progress,device)
  }
  if((b==='EV3'||b==='NXT')&&(m==='bt'||m==='legacy')){
   let verified;
   try{
    status('Bluetooth · ждём ответ '+b+'…');
    const result=await brain(b,'bt',connectOnly?null:output,progress,device,name=>{verified=name});
    remember(b,m,device,verified);
    if(connectOnly){dialog.close();return}
    return result
   }catch(e){
    if(verified)throw Error('Bluetooth · '+verified+' · '+e.message.replace('Проверь порт и кабель.','Проверь связь с блоком.'));
    await forget(b);await refresh();list.value='-1';controls();
    throw Error('Нет ответа '+b+' по Bluetooth. Передача файла не начиналась. Проверь сопряжение и закрой другие программы, подключённые к блоку.'+(b==='EV3'?' В настройках Bluetooth на EV3 отключи режим iPhone/iPad/iPod.':'')+(phone?'':' При ручном выборе нужен исходящий COM-порт этого блока.'))
   }
  }
  if(finishSelection())return;
  return avr?arduino(b,m,output,progress,device):b==='SPIKE'?spike(m,output,progress,device):b==='IQ2'?vex(output,progress,device):brain(b,m==='legacy'?'bt':m,output,progress,device)
 });
 single.onclick=run(()=>disk(output,false,b,progress));
 meter.hidden=true;buildBtn.hidden=file.hidden=$('vexLink').hidden=true;
 status('');list.replaceChildren();lock(false);dialog.showModal();info();controls();refresh();
 if(!connectOnly&&!exportOnly)prepareNow()
}
