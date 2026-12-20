import {wire,display,elapsed} from './studio.js';
import {switchModel} from './switch.js';
import {uploadDialog,build,languageFor} from './connect.js';
import {folder,repository,fresh,pack,unpack,ext,platform,visual} from './projects.js';
import {preset,fieldEditor} from './field.js';
const $=i=>document.getElementById(i),show=(el,b=true)=>el.hidden=!b;
const lang={python:'Python',cpp:'C++',basic:'BASIC',c:'C',arduino:'Arduino C++',nxc:'NXC',blocks:'Блоки',diagram:'Блок-схема'};
const families=[
 ['ZMROBO','E6, M6 и E7','zmrobo-mecanum','#277e793d',['E6','M6','E7']],
 ['LEGO Mindstorms','EV3, NXT и SPIKE','lego-ev3','#85602942',['EV3','SPIKE','NXT']],
 ['VEX IQ','IQ 1, IQ 2','vex-sprint','#3966ab49',['IQ1','IQ2']],
 ['Arduino','Программы для Uno, Nano и Mega','arduino-uno','#26848a33',['UNO','NANO','MEGA']],
 ['2D-модель','Поле и трассы для роботов','model-2d-dark','#4d5e8559',['E6','M6','E7']],
 ['3D-модель','Пространственные полигоны и физика','model-3d-big-journey','#4d658c49',['E6','M6','E7']],
 ['Конструктор роботов','Сборка, инструкции и запуск в 3D','roboforma-e7','#84983e38',[]],
 ['Аквароботы','Водные полигоны и испытания в бассейне','aqua-pool','',[]]
];
const modes={E6:['python','blocks','diagram','cpp','c'],E7:['python','blocks','diagram','cpp','c'],M6:['python','blocks','diagram','cpp','c'],EV3:['python','basic','cpp','blocks','diagram'],SPIKE:['python','blocks','diagram'],NXT:['nxc','blocks'],IQ1:['cpp','blocks','diagram'],IQ2:['cpp','python','blocks','diagram'],UNO:['arduino'],NANO:['arduino'],MEGA:['arduino']};
let current,editor,view='',dirty=false,loaded=false,family,pending=null,toastTimer,worker,ready3=false,frameChanged=false;
let dark=localStorage.getItem('rm.theme')!=='light';document.body.classList.toggle('light',!dark);
const sim=p=>platform(p.controller)==='zmrobo'&&(p.kind==='python'||visual(p.kind));
const spatial=p=>sim(p)||p.controller==='IQ2'&&(p.kind==='python'||visual(p.kind));
const field=fieldEditor(()=>{if(current?.payload)current.payload.fieldEdited=true;mark()});
const mark=()=>{dirty=true;$('save').textContent='Сохранить *'};
function toast(s){$('toast').textContent=s;show($('toast'));clearTimeout(toastTimer);toastTimer=setTimeout(()=>show($('toast'),false),5200)}
function message(s){$('status').textContent=s}
function log(s){let out=$('console');out.textContent=(out.textContent+s).slice(-20000);out.scrollTop=out.scrollHeight;$('last').textContent=out.textContent.trim().split('\n').pop().slice(-48)}
function error(e){let text=e.message||String(e);toast(text);if(current&&current.kind==='robomost'){log('\n'+text+'\n');$('out').open=true}console.warn(text)}
window.addEventListener('unhandledrejection',e=>error(e.reason));
window.addEventListener('error',e=>{if(e.message)error(e.message)});
window.addEventListener('beforeunload',e=>{if(dirty){e.preventDefault();e.returnValue=''}});
const btn=(text,handler)=>{let b=document.createElement('button');b.textContent=text;b.onclick=handler;return b};
const plug='M8 2v3 M16 2v3 M6 5h12q2 0 2 2v12q0 2-2 2H6q-2 0-2-2V7q0-2 2-2 M8 9h8v5H8z M12 14v4 M9 17h6';
const cube='M12 1l10 5.5V18L12 23 2 18V6.5z M2 6.5L12 12l10-5.5 M12 12v11';
const icons=['M4 2h16v20H4z M7 5h4v4H7z M15 5h2v4h-2z M7 13h10 M7 17h10',plug,plug,
'M3 5h18v14H3z M2 8h3v7H2z M9 9h7v6H9z M7 2v3 M12 2v3 M17 2v3 M7 19v3 M12 19v3 M17 19v3',
'M2 3h20v18H2z M3 16c12 3 6-11 18-8 M8 6v12 M16 6v12',cube,cube+' M10 6h4 M6 12v3 M18 12v3',
'M1 6q5-6 11 0t11 0 M1 12q5-6 11 0t11 0 M1 18q5-6 11 0t11 0'];
for(const i of [1,0,2,3,4,5,7,6]){
 const [title,subtitle,image]=families[i];
 const b=btn('',()=>i===6?openDoc(fresh('roboforma','Новая модель',null)):i===7?info('Аквароботы','<p>Водные полигоны доступны в настольном RoboMost.</p>'):choose(i));b.className='card';b.dataset.family=i;
 b.innerHTML='<i><svg viewBox="-1 -1 26 26" fill="none" stroke="currentColor" stroke-linejoin="round" stroke-linecap="round" stroke-width="1.5" aria-hidden="true"><path d="'+icons[i]+'"/></svg></i>';
 const strong=document.createElement('strong'),sub=document.createElement('span'),im=new Image();im.src='home/card-layers-2x/'+image+'.png';im.alt='';strong.textContent=title;sub.textContent=subtitle;b.append(strong,sub,im);$('cards').append(b)
}
families.push(['Новый проект','','','',Object.keys(modes)]);
$('createAll').onclick=()=>choose(8);
$('openProjects').onclick=()=>$('chooser').showModal();
$('dismiss').onclick=()=>$('chooser').close();
$('pickFolder').onclick=()=>{$('chooser').close();$('folder').click()};
const formats=$('file').accept;
$('pickProject').onclick=()=>{$('chooser').close();$('file').accept='.robomost,.rforma';$('file').click()};
$('openProgram').onclick=()=>{$('file').accept=formats.replace('.robomost,.rforma,','');$('file').click()};
$('color').onclick=()=>$('theme').click();
function info(title,html){$('infoTitle').textContent=title;$('infoText').innerHTML=html;$('info').showModal()}
$('about').onclick=()=>info('RoboMost 2.0.0','<p>Проекты сохраняются в текущем браузере. Для переноса на другой компьютер нажми «Скачать».</p><p>Для записи на контроллер открой программу и нажми F6. После сборки выбери устройство в браузере. Для VEX IQ первого поколения доступен экспорт проекта в VEXcode IQ.</p><p>Программа создана с помощью искусственного интеллекта.</p><a href="THIRD_PARTY_NOTICES.md">Сторонние компоненты</a>');
$('changes').onclick=()=>info('Список изменений','<h3>2.0.0</h3><ul><li>Смена E6, M6 и E7 внутри программы. Новые проекты без демонстрационной поездки.</li><li>Меню и панель команд настольного редактора. Поиск разрешённых устройств.</li><li>Загрузка через браузер по USB или Bluetooth. Для VEX IQ1 предусмотрен обмен с VEXcode IQ.</li><li>Главный экран и стартовая трасса «Линия S · широкая».</li><li>В RoboForma можно выбирать несколько наборов, настраивать клавиши и прокладывать пневматические трубки по точкам.</li></ul>');
function fontSize(){const n=Number(localStorage.getItem('rm.size'));return [13,15,17,19,21].includes(n)?n:15}
function font(){document.body.style.setProperty('--editor-font',fontSize()+'px')}font();
$('settings').onclick=()=>{
 info('Настройки','<label>Размер шрифта в редакторе кода<select id="size"></select></label><label>Контроллер для нового проекта<select id="defaultBoard"></select></label><button class="primary">Готово</button>');
 options('size',[13,15,17,19,21]);$('size').value=fontSize();$('size').onchange=()=>{localStorage.setItem('rm.size',$('size').value);font()};
 options('defaultBoard',Object.keys(modes));$('defaultBoard').value=localStorage.getItem('rm.board')||'E6';$('defaultBoard').onchange=()=>localStorage.setItem('rm.board',$('defaultBoard').value)
};
function transferData(){
 snapshot();const p=current.payload;
 return {controller:p.controller,kind:p.kind,name:current.name,language:p.visual?.codeLanguage,enhanced:p.visual?.nxtEnhancedFirmware===true,source:source()}
}
async function retarget(board,upload=false){
 const p=current.payload;
 if(!p||!loaded||worker){toast('Останови программу и дождись готовности редактора.');return false}
 if(board===p.controller)return true;
 snapshot();
 const original=current;
 $('target').disabled=true;
 try{if(!await switchModel(p,board,upload)||original!==current)return false}
 finally{if(original===current)$('target').disabled=false}
 ready3=false;frameChanged=false;$('three').src='about:blank';field.init(p);
 if(visual(p.kind)){
   loaded=false;enableTools(false);
   send('visual',{type:'initialize',project:p.visual,robot:{controller:board,platform:'zmrobo'},revision:crypto.randomUUID(),dark});
 }
 $('meta').textContent=board+' · '+lang[p.kind];display(current,view,!!editor);mark();
 message('Контроллер программы — '+board);editor?.focus();return true
}
$('target').onchange=async()=>{try{await retarget($('target').value)}finally{$('target').value=current.payload.controller}};
function hardware(connect){
 try{
  if(worker)stop();
  const data=connect?{controller:current.payload.controller,kind:current.payload.kind,name:current.name,source:editor?.state.doc.toString()||''}:transferData();
  uploadDialog(data,connect,async board=>{
   if(!await retarget(board,true))return;
   if(visual(current.payload.kind)){
    const until=performance.now()+5000;
    while(!loaded&&performance.now()<until)await new Promise(r=>setTimeout(r,40));
    if(!loaded)throw Error('Не удалось заново открыть программу. Проверь команды перед отправкой.')
   }
   return transferData()
  })
 }catch(e){info('Проверь программу','<pre id="buildError"></pre>');$('buildError').textContent=e.message}
}
$('uploadRobot').onclick=()=>hardware(false);
$('connect').onclick=()=>hardware(true);
$('checkCode').onclick=async()=>{
 const doc=current;$('out').open=true;$('checkCode').disabled=true;
 try{
  const data=transferData();log('Проверка · '+data.controller+'\n');
  const a=await build(data,languageFor(data),1);
  if(current===doc)log('Проверка завершена · '+data.controller+' · '+a.filename+'\n')
 }catch(e){if(current===doc)error(e)}finally{if(current===doc)$('checkCode').disabled=false}
};
wire(()=>current,()=>editor,field,mark,()=>!!worker,toast);
function hotkey(e){
 if(['F6','F7'].includes(e.key)&&loaded&&current?.kind==='robomost'&&!document.querySelector('dialog[open]')){
  e.preventDefault();e.stopImmediatePropagation();if(!e.repeat)$(e.key==='F7'?'checkCode':'uploadRobot').click()
 }
}
window.addEventListener('keydown',hotkey,true);

async function recent(){
 const box=$('recent');box.replaceChildren();
 const list=await repository.list();
 if(!list.length){const p=document.createElement('p');p.textContent='Здесь появятся сохранённые программы и модели RoboForma.';box.append(p)}
 for(let d of list){
  const row=document.createElement('div'),label=document.createElement('span');row.className='line';
  label.textContent=(d.kind==='roboforma'?'RoboForma':d.payload.controller+' · '+lang[d.payload.kind])+'   ·   '+new Date(d.modified).toLocaleString('ru',{dateStyle:'short',timeStyle:'short'});
  const del=btn('Удалить',async()=>{if(confirm('Удалить «'+d.name+'» из этого браузера?')){await repository.remove(d);await recent()}});
  row.append(btn(d.name,()=>openDoc(d)),label,del);box.append(row)
 }
}
recent();
function options(id,values,labels={}){$(id).replaceChildren(...values.map(v=>new Option(labels[v]||v,v)))}
function choose(i,file=null){
 family=i;pending=file;$('family').textContent=file?'Открыть программу':families[i][0];$('name').value=file?.name||'Новый проект';
 options('controller',file?Object.keys(modes).filter(k=>modes[k].includes(file.kind)):families[i][4]);const pref=localStorage.getItem('rm.board');if([...$('controller').options].some(o=>o.value===pref))$('controller').value=pref;$('controller').onchange();$('new').showModal();$('name').select();
}
$('controller').onchange=()=>{
 const items=modes[$('controller').value];options('kind',pending?[pending.kind]:[4,5].includes(family)?items.filter(kind=>sim({controller:$('controller').value,kind})):items,lang);$('kind').onchange()
};
$('kind').onchange=()=>{const p={kind:$('kind').value,controller:$('controller').value};
 $('support').textContent=(sim(p)?'Запуск на моделях 2D и 3D. ':spatial(p)?'Запуск на модели 3D. ':'')+(p.controller==='IQ1'?'Экспорт .iqcpp для отправки из VEXcode IQ в браузере.':'Для передачи на контроллер нажми «Загрузить» или F6.');};
$('cancel').onclick=()=>$('new').close();
$('create').onsubmit=async e=>{
 e.preventDefault();$('new').close();const controller=$('controller').value,kind=$('kind').value;
 const p={kind,controller,field:'wide',code:pending?.code??sample(controller,kind),visual:pending?.visual};
 await openDoc(fresh('robomost',$('name').value.trim()||'Новый проект',p),family===4?'two':family===5?'three':'code')
};
function sample(c,k){
 if(visual(k))return '';
 if(k==='python'&&platform(c)==='zmrobo')return 'import rcu\n\ndef task1():\n    pass\n\ntask1()\n';
 if(c==='IQ2'&&k==='python')return 'from vex import *\n\nbrain = Brain()\n';
 if(c==='SPIKE'&&k==='python')return 'import runloop\n\nasync def main():\n    pass\n\nrunloop.run(main())\n';
 if(c==='EV3'&&k==='python')return 'import ev3\n';
 if(k==='basic')return '';
 if(k==='arduino')return 'void setup() {\n}\n\nvoid loop() {\n}\n';
 if(k==='nxc')return '#include "RoboMostNXT.h"\n\ntask main()\n{\n}\n';
 if(platform(c)==='zmrobo')return '#define _TASK_1_ 1\n#include "zmrobo.h"\n\nvoid task1(void) {\n}\n';
 if(platform(c)==='vex')return '#include "vex.h"\nusing namespace vex;\nint main() {\n    return 0;\n}\n';
 return 'int main()\n{\n    return 0;\n}\n';
}
const canLeave=()=>!dirty||confirm('Есть несохранённые изменения. Выйти без сохранения?');
function closeDoc(){
 stop();ready3=false;loaded=false;current=null;dirty=false;view='';frameChanged=false;
 editor?.destroy();editor=null;
 for(const id of ['three','visual']){$(id).src='about:blank';show($(id),false)}
 $('console').textContent=$('last').textContent='';$('out').open=false;
}
$('home').onclick=()=>{if(!canLeave())return;closeDoc();document.body.classList.add('front');show($('into3d'),false);show($('openFolder'));for(let id of ['work','doc','save','export'])show($(id),false);show($('start'));show($('ver'));recent()};
$('openFolder').onclick=()=>$('folder').click();
$('folder').onchange=async()=>{
 const files=[...$('folder').files];$('folder').value='';if(!files.length)return;
 const payload=await folder(files);await openDoc(fresh('robomost',files[0].webkitRelativePath.split('/')[0],payload))
};
$('open').onclick=()=>{$('file').accept=formats;$('file').click()};
$('file').onchange=async()=>{
 const file=$('file').files[0];$('file').value='';if(!file)return;
 if(file.size>134217728)throw Error('Размер файла превышает 128 МиБ.');
 const name=file.name.replace(/\.[^.]+$/,''),suffix=file.name.split('.').pop().toLowerCase();
 if(suffix==='robomost')return openDoc(fresh('robomost',name,await unpack(file)));
 if(suffix==='rforma')return openDoc(fresh('roboforma',name,JSON.parse(await file.text())));
 const kind=['bas','bp'].includes(suffix)?'basic':Object.keys(ext).find(k=>ext[k]===suffix);
 if(!kind)throw Error('Формат файла не поддерживается.');
 const code=await file.text();if(!visual(kind))return choose(0,{name,kind,code});
 const model=JSON.parse(code);await openDoc(fresh('robomost',name,{kind,controller:model.controller||'E6',visual:model,field:'wide'}))
};
function cm(p){editor?.destroy();editor=makeEditor($('code'),p.code,p.kind,dark,mark)}
$('theme').onclick=()=>{dark=!dark;localStorage.setItem('rm.theme',dark?'dark':'light');document.body.classList.toggle('light',!dark);refresh2DImage();if(editor){current.payload.code=editor.state.doc.toString();cm(current.payload)}for(let id of ['visual','three'])send(id,{type:'theme',dark,light:!dark,blue:false})};
$('title').oninput=mark;
$('into3d').onclick=async()=>{
 if(!loaded)return;
 const w=$('visual').contentWindow;
 const scene3D=await w.rmLibrary.scene();
 const c=scene3D.options.controller;
 if(platform(c)!=='zmrobo'&&c!=='IQ2')throw Error('Для этой сборки используйте «Экспорт» в RoboForma и откройте файл в приложении. Веб-симулятор сейчас запускает E6, M6, E7 и IQ2.');
 snapshot();const saved=await repository.write(current);current.revision=saved.revision;w.rmLibrary.saved();dirty=false;
 const code=sample(c,'python');
 await openDoc(fresh('robomost',current.name+' · 3D',{controller:c,kind:'python',code,scene3D,field:'wide',modelId:current.id}),'three');
};

async function openDoc(doc,initial='code'){
 if(!canLeave())return;
 const rf=doc.kind==='roboforma',p=doc.payload;show($('into3d'),rf);show($('openFolder'),false);
 if(!rf){if(!Object.hasOwn(modes,p.controller)||!Object.hasOwn(lang,p.kind))throw Error('Этот контроллер пока не поддерживается.');
 p.scene??=await preset(p.field,p.controller);if(p.scene3D&&spatial(p))initial='three'}
 closeDoc();enableTools(false);document.body.classList.remove('front');current=doc;show($('start'),false);show($('ver'),false);
 for(const id of ['work','doc','save','export'])show($(id));
 for(const id of ['bar','out'])show($(id),!rf);
 $('title').value=doc.name;$('meta').textContent=rf?'RoboForma':p.controller+' · '+lang[p.kind];$('save').textContent='Сохранить';
 $('codeTab').textContent=rf?'Модель':'Код';$('twoTab').disabled=$('threeTab').disabled=rf;
 if(!rf){
  $('uploadRobot').querySelector('b').textContent=p.controller==='IQ1'?'В VEXcode IQ':'Загрузить на робота';
  $('twoTab').disabled=!sim(p);$('threeTab').disabled=!spatial(p);
  $('twoTab').title=sim(p)?'Запуск 2D':'Для этого режима нет 2D-симуляции в браузере';
  $('threeTab').title=spatial(p)?'Запуск 3D':'Для этого режима нет 3D-симуляции в браузере'
 }
 if(!rf&&platform(p.controller)==='zmrobo')field.init(p);
 if(rf||visual(p.kind)){
  const page=rf?'roboforma/editor.html':'blocks/'+(p.kind==='diagram'?'diagram.html':platform(p.controller)==='zmrobo'?'zmrobo.html':p.controller==='NXT'?'nxt.html':p.controller==='SPIKE'?'spike.html':platform(p.controller)==='vex'?'vex.html?vexController='+p.controller:'index.html');
  $('visual').onload=async()=>{
   if(current===doc&&!rf)$('visual').contentWindow.addEventListener('keydown',hotkey,true);
   if(current!==doc||!rf||!$('visual').contentWindow.formaBoot)return;
   const w=$('visual').contentWindow;await w.formaBoot;
   if(p)await w.rmLibrary.load(p);loaded=true;enableTools(true);
   w.document.querySelector('.brand')?.addEventListener('click',e=>{e.preventDefault();$('home').click()});
   w.document.addEventListener('pointerup',()=>{if(w.rmLibrary.dirty())mark()});
   w.document.addEventListener('keyup',()=>{if(w.rmLibrary.dirty())mark()})
  };
  $('visual').src=page;message('Загрузка…');
 }else{cm(p);loaded=true;enableTools(true)}
 $('out').open=!rf&&initial==='code'&&!!editor;elapsed(0);await changeView(initial);
}
function enableTools(ready){
 for(const id of ['save','export','uploadRobot','uploadTop','into3d','target','checkCode'])$(id).disabled=!ready;
}
function getVisual(){return $('visual').contentWindow.RoboMostEditor}
function snapshot(){
 if(!loaded)throw Error('Редактор ещё загружается.');
 if(ready3&&current.kind==='robomost')current.payload.scene3D=$('three').contentWindow.RMWebScene.snapshot();
 current.name=$('title').value.trim()||'Проект';
 const p=current.payload;
 if(current.kind==='roboforma')current.payload=$('visual').contentWindow.rmLibrary.get();
 else if(editor)p.code=editor.state.doc.toString();else p.visual=getVisual().project();
}
$('save').onclick=async()=>{
 snapshot();const d=current;$('save').disabled=true;dirty=false;
 try{const saved=await repository.write(d);if(current===d){d.revision=saved.revision;if(!dirty){$('save').textContent='Сохранено';if(current.kind==='roboforma')$('visual').contentWindow.rmLibrary.saved()}toast('Сохранено в этом браузере')}}
 catch(e){mark();throw e}finally{$('save').disabled=false}
};
$('export').onclick=async()=>{
 snapshot();const d=current,rf=d.kind==='roboforma',blob=rf?new Blob([JSON.stringify(d.payload)],{type:'application/json'}):await pack(d);
 const raw=!rf&&['NANO','MEGA'].includes(d.payload.controller);
 const a=document.createElement('a');a.href=URL.createObjectURL(raw?new Blob([d.payload.code],{type:'text/plain'}):blob);a.download=d.name.replace(/[\\/:*?"<>|]+/g,'_')+(rf?'.rforma':raw?'.ino':'.robomost');a.click();setTimeout(()=>URL.revokeObjectURL(a.href),30000)
};
window.addEventListener('keydown',e=>{if(current&&(e.ctrlKey||e.metaKey)&&e.code==='KeyS'){e.preventDefault();$('save').click()}});
function send(id,payload){$(id).contentWindow.postMessage({rmIn:payload},location.origin)}
const tell=message=>send('three',{type:'scene',message});
function source(){
 if(editor)return editor.state.doc.toString();
 const result=getVisual()?.compile();
 if(!result)throw Error('Подождите загрузки программы.');
 if(result.errors?.length)throw Error(result.errors.map(m=>m.message||m).join('\n'));
 return result.code||result.source||'';
}
async function changeView(next){
 if(worker)stop();
 view=next;display(current,next,!!editor);
 for(const tab of ['code','two','three']){$(tab+'Tab').classList.toggle('active',tab===view);show($(tab),tab===view&&(tab!=='code'||!!editor))}
 show($('visual'),next==='code'&&!editor);
 const p=current.payload;if(current.kind==='roboforma')return;
 if(next==='three'){
  if(!ready3){$('three').src='simulator3d/index.html';message('Загрузка 3D…')}
  else await connect3(false)
 }else message(sim(p)?(next==='code'?'Остановлено':p.controller+' · 2D'):spatial(p)?'Запуск в 3D · Python':p.kind==='python'?'Стандартный Python':'Загрузка на робота · F6');
 $('run').disabled=(!spatial(p)&&p.kind!=='python')||(view==='three'&&!ready3)||!loaded;
 editor?.requestMeasure();getVisual()?.workspace?.resize?.()
}
for(const v of ['code','two','three'])$(v+'Tab').onclick=()=>changeView(v);
$('field').onchange=async()=>{
 const p=current.payload;const id=$('field').value;
 if(p.original){$('field').value=p.field;throw Error('Чтобы заменить поле, создайте новый проект. В исходном файле могут быть другие роботы и программы.')}
 const next=await preset(id,p.controller);next.robots[0]={...p.scene.robots[0],x:next.robots[0].x,y:next.robots[0].y,angle:next.robots[0].angle};
 p.scene=next;p.field=id;field.init(p);ready3=false;p.scene3D=null;$('three').src='about:blank';mark();
};
let runId=0,replyBuffer,failed=false;
function stop(done=false){
 if(worker){worker.terminate();worker=null;if(view==='three')tell({kind:done?'finished':'stopped'})}
 $('stop').disabled=true;$('run').disabled=!current||current.kind!=='robomost'||(!spatial(current.payload)&&current.payload.kind!=='python');
 for(let id of ['field','reset','left','right','lightL','lightR','sonar','cells'])$(id).disabled=false;
 message(failed?'Ошибка':done?'Завершено':'Остановлено');
}
$('stop').onclick=()=>stop();
function requestRun(remote){
 if(!crossOriginIsolated||typeof SharedArrayBuffer==='undefined')throw Error('Для запуска откройте RoboMost в отдельной вкладке Chrome или Edge по HTTPS.');
 if(worker)return;
 const p=current.payload,program={filename:'/main.py',source:source()};
 if(!program.source.trim())throw Error('Добавьте команды в программу.');
 const request={program};
 if(remote){
   const o=remote.options;
   if(p.controller==='IQ2'&&visual(p.kind)&&getVisual().project().codeLanguage!=='python'&&program.source.includes('#include'))throw Error('Для запуска VEX IQ2 в браузере выберите Python в редакторе.');
   if(o.controller!==p.controller)throw Error('Выберите в 3D робота '+p.controller);
   const ports=o.ports||[1,3];
   request.robot={model:o.controller,drive:o.drive,wheel_ports:ports,count:o.controller==='E7'?8:4,sensors:Object.fromEntries(Object.entries(o.devices||{}).map(([k,v])=>[k,[v.kind,0,0,0]])),left:ports[0],right:ports[1],left_mount_sign:1,reversed:o.reversed||[false,false],encoders:{},cells:remote.cells||{},targets:{}};
 }else if(sim(p)){request.scene=field.scene();field.paint(null)}
 else request.plain=true;
 $('console').textContent=$('last').textContent='';message('Запуск Python…');failed=false;
 worker=new Worker('worker.js');const w=worker,seq=++runId;
 replyBuffer=new SharedArrayBuffer(1048576);
 $('stop').disabled=false;$('run').disabled=true;
 for(let id of ['field','reset','left','right','lightL','lightR','sonar','cells'])$(id).disabled=true;
 w.onerror=e=>{if(worker===w){failed=true;error(e.message);stop()}};
 w.onmessage=({data:m})=>{
  if(worker!==w)return;
  switch(m.kind){
   case 'ready':message('Выполняется');if(remote)tell({kind:'started'});break;
   case 'call':tell({...m,id:seq+'-'+m.id});break;
   case 'log':log(m.text);$('out').open=true;break;
   case 'state':elapsed(m.time);field.paint(m);break;
   case 'error':failed=true;error(m.text);break;
   case 'display':case 'variables':if(remote)tell(m);else if(m.text)log(m.text+'\n');break;
   case 'done':stop(true);break;
  }
 };
 w.postMessage({request,buffer:replyBuffer})
}
$('run').onclick=async()=>{
 if(view==='three'){await connect3(false);$('three').contentWindow.RMWebScene.play();return}
 if(view==='code'&&current.payload.controller==='IQ2'){await changeView('three');if(!ready3){frameChanged=true;return}return $('three').contentWindow.RMWebScene.play()}
 if(view==='code'&&sim(current.payload))await changeView('two');requestRun()
};
async function connect3(first){
 const p=current.payload,api=$('three').contentWindow.RMWebScene;
 const profile=({IQ2:'vex-sprint',E7:'e7',M6:'camera-m6-forward'})[p.controller]||'robot1';
 let polygon;
 if(first&&!p.scene3D?.fieldData&&p.field!=='empty'){
  const items=await fetch('simulator3d/all-presets.json').then(r=>r.json());polygon=items.find(a=>a.id===p.field);
 }
 await api.connect(profile,polygon,{title:current.name,code:editor?.state.doc.toString()||''});
 ready3=true;message('3D · '+p.controller);$('run').disabled=!loaded;
}
window.addEventListener('message',async event=>{
 if(!current||event.origin!==location.origin)return;
 const d=event.data?.rmOut;if(!d)return;
 if(event.source===$('visual').contentWindow){
  const p=current.payload;
  if(d.type==='ready'&&current.kind==='robomost'){
   const controller=p.controller,base=p.kind==='diagram'?null:{...getVisual().project(),controller,...(controller==='IQ2'?{codeLanguage:'python'}:{})};
   send('visual',{type:'initialize',project:p.visual||base,robot:{controller,platform:platform(controller)},revision:'1',dark})
  }else if(d.type==='initialized'){loaded=true;enableTools(true);message('Готово');$('run').disabled=!spatial(p)||view==='three'&&!ready3}
  else if(d.type==='change'&&loaded&&!d.initial&&!d.result?.initial)mark();
  else if(d.type==='e6-preview'||d.type==='ev3-preview')send('visual',{...d,error:'Предпросмотр на другом языке доступен в приложении.'});
  else if(d.type==='error')error(d.message);
  else if(d.type==='save'||(d.type==='file'&&d.action==='save'))$('save').click();
  else if(d.type==='compile'&&current.kind==='robomost')$('checkCode').click();
  else if(d.type==='open2d')$('twoTab').click();
  else if(d.type==='run2d'&&sim(p)){$('twoTab').click();$('run').click()}
  else if(d.type==='stop')$('stop').click();
  else if(d.type==='file'&&['open','new','saveAs'].includes(d.action))$(({open:'open',new:'createAll',saveAs:'export'})[d.action]).click();
  else if(d.type==='connect'&&current.kind==='robomost'&&!$('hardware').open)$('connect').click();
  else if(d.type==='upload'&&current.kind==='robomost'&&!$('hardware').open)$('uploadRobot').click();
  return
 }
 if(event.source!==$('three').contentWindow)return;
 if($('three').getAttribute('src')==='about:blank')return;
 if(d.type==='boot'){send('three',{type:'boot',state:current.payload.scene3D||{}});return}
 if(d.type==='state'&&ready3&&d.state?.options){current.payload.scene3D=d.state;return}
 if(d.type!=='scene')return;
 const m=d.message;
 if(m.kind==='ready'){
  const host=$('three').contentWindow;
  await connect3(true);if(frameChanged&&view==='three'){frameChanged=false;host.RMWebScene.play()}
  host.addEventListener('keydown',hotkey,true);
  host.document.querySelector('#openBound').onclick=()=>changeView('code');
  host.document.addEventListener('change',()=>{if(!worker)mark()});
  host.document.querySelector('#programHint').textContent='Программа открыта в основной вкладке. Для редактирования вернитесь к коду.';
 }
 if(m.kind==='run'){try{requestRun(m)}catch(e){tell({kind:'stopped'});error(e)}}
 if(m.kind==='stop')stop();
 if(m.kind==='frontendError')error(m.text);
 if(m.kind==='reply'&&worker&&String(m.id).startsWith(runId+'-')){
  const h=new Int32Array(replyBuffer,0,2),data=new Uint8Array(replyBuffer,8);
  let b=new TextEncoder().encode(JSON.stringify(m));
  if(b.length>data.length)b=new TextEncoder().encode('{"error":"Слишком большой ответ 3D"}');
  data.set(b);h[1]=b.length;Atomics.store(h,0,1);Atomics.notify(h,0);
 }
});

function refresh2DImage(){document.querySelector('[data-family="4"] img').src='home/card-layers-2x/model-2d-'+(dark?'dark':'light')+'.png'}refresh2DImage();

if(new URLSearchParams(location.search).get('open')==='roboforma'){
 history.replaceState(null,'',location.pathname);
 document.querySelector('[data-family="6"]').click()
}
