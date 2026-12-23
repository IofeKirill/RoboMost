import {tag,memory} from './controls.js';
import {iqTree,iqInsert,iqSetup} from './iq.js';
import {platform} from './projects.js';
import {showSelection} from './devices.js';
const $=i=>document.getElementById(i);
const el=(tag,text,cls)=>{let a=document.createElement(tag);if(text!=null)a.textContent=text;if(cls)a.className=cls;return a};
let doc,editor,hidden=innerWidth<681,mode='',items={},icons={},basic=localStorage.getItem('rm.basic')==='yes',visibleMap=false;
export function elapsed(sec){$('chrono').textContent=(+sec||0).toFixed(2)+' с'}
function palette(p){
 const c=p.controller;
 return platform(c)==='zmrobo'?c+(p.kind==='python'?'':'C'):c==='EV3'?c+({python:'Python',basic:'Basic'}[p.kind]||''):platform(c)==='vex'?'Vex'+p.kind:p.kind==='arduino'?'Arduino':c==='SPIKE'&&/\b(from|import)\s+pybricks/.test(p.code)?'Pybricks':c
}
let helpDelay;
function hideHelp(){clearTimeout(helpDelay);$('help').hidden=true}
function drawMap(){
 if(!visibleMap||!editor())return;
 const canvas=$('overview'),w=canvas.width,h=canvas.height,ctx=canvas.getContext('2d'),lines=editor().state.doc;
 ctx.clearRect(0,0,w,h);ctx.fillStyle='#849ab6';ctx.font='3px monospace';
 const k=Math.min(4,h/lines.lines);
 for(let i=0;i<lines.lines;i+=Math.max(1,Math.floor(1/k)))ctx.fillText(lines.line(i+1).text.slice(0,54),0,i*k+3)
}
function insert(row){
 const ed=editor();if(!ed||!row.snippet)return;
 if(document.body.classList.contains('compact')&&!ed.state.selection.main.empty)ed.dispatch({selection:{anchor:ed.state.selection.main.head}});
 if(row.iq)return iqInsert(ed,doc().payload,row,()=>$('ports').click());
 const from=ed.state.selection.main.from,to=ed.state.selection.main.to,start=ed.state.doc.lineAt(from);
 const indent=start.text.match(/^\s*/)[0];
 let text=String(row.snippet).replace(/\$\{\d+:([^}]+)\}/g,'$1').replace(/\$\d+/g,'').replace(/\n/g,'\n'+indent);
 const source=ed.state.doc.toString(),p=doc().payload,imports=[];
 if(p.kind==='python'&&platform(p.controller)==='zmrobo'){
  const mod=row.id.split('.')[0];
  if(/^[a-zA-Z_]\w*$/.test(mod)&&text.includes(mod+'.')&&!new RegExp('^\\s*import\\s+([^#\\n]+,\\s*)?'+mod+'\\b','m').test(source))imports.push('import '+mod+'\n')
 }
 const prefix=imports.join(''),change={from,to,insert:text};
 if(!from)change.insert=prefix+text;
 ed.dispatch({changes:from&&prefix?[{from:0,insert:prefix},change]:change,selection:{anchor:from+prefix.length+text.length},scrollIntoView:true});ed.focus();drawMap()
}
function favorites(){try{return new Set(JSON.parse(localStorage.getItem('rm.fav.'+mode)||'[]'))}catch{return new Set()}}
function help(row){
 $('help').hidden=false;
 const body=$('helpBody'),fav=favorites(),star=el('button',fav.has(row.id)?'★ В избранном':'☆ В избранное');
 star.onclick=()=>{if(fav.has(row.id))fav.delete(row.id);else fav.add(row.id);localStorage.setItem('rm.fav.'+mode,JSON.stringify([...fav]));render();help(row)};
 const copy=el('button','Вставить');copy.disabled=!row.snippet;copy.onclick=()=>insert(row);
 body.replaceChildren(el('h3',row.title),star,' ',copy);
 if(row.signature)body.append(el('pre',row.signature));
 if(row.description)body.append(el('p',row.description));
 if(row.example)body.append(el('h4','Пример'),el('pre',row.example));
 body.scrollTop=0
}
function render(){
 const tree=$('tree'),fav=favorites(),groups=new Map([['Избранное',[]]]);
 const iq=mode.startsWith('Vex')&&doc()?.payload;
 let choices={};
 if(iq){const data=iqTree(iq,basic);items=data.items;choices=data.choices}
 $('basicList').textContent=basic?'Показать все команды':'Только основные команды';
 for(const [key,rows] of Object.entries(items)){
  const group=iq?key:key.split(' / ')[0];
  if(!groups.has(group))groups.set(group,[]);
  for(const row of rows){
   if(fav.has(row.id))groups.get('Избранное').push(row);
   if(!basic||row.basic)groups.get(group).push(row)
  }
 }
 const colors={'Избранное':'#ffc559','Контроллер':'#d7e982','Моторы':'#ffb451','Датчики':'#63d9a6','Экран':'#92baff','Сервоприводы':'#ffad43','Bluetooth':'#59d2d7','Звуки':'#ff9bce','Матричный экран':'#8cbdff','Исполнительные устройства':'#adc0d3','Радиосвязь':'#5bd1da','IoT':'#5bd1da','Колёсная база':'#ffb451','Циклы, условия и функции':'#d79be4'};
 const order=iq?['Избранное','Моторы','Движение','Датчики','Камеры','Пневматика','Пульт','Экран и звук','Ожидание и время','Циклы и условия']:Object.keys(colors),rank=k=>order.includes(k)?order.indexOf(k):100;
 const opened=[...tree.querySelectorAll('details[open]')].map(e=>e.dataset.name);
 tree.replaceChildren();
 const folders=new Map();
 function parent(key){
  if(!key)return tree;
  if(folders.has(key))return folders.get(key);
  const a=key.split(' / '),label=a.pop(),container=parent(a.join(' / '));
  const d=el('details'),head=el('summary'),ic=icons[key]||icons[key.split(' / ')[0]]||icons['Контроллер'],img=new Image(18,18);
  if(ic)img.src='data:image/png;base64,'+ic[1];img.alt='';head.append(img,label);head.style.setProperty('--tone',colors[key]||ic?.[0]||'#aec9dd');
  d.open=opened.includes(key);d.dataset.name=key;d.append(head);
  if(choices[key]){const pick=choices[key];pick.onchange=()=>{iq.vexSelected??={};iq.vexSelected[key]=pick.value;render()};d.append(pick)}
  container.append(d);folders.set(key,d);return d
 }
 for(const [key,rows] of [...groups].sort(([a],[b])=>rank(a.split(' / ')[0])-rank(b.split(' / ')[0]))){
  if(!rows.length&&key!=='Избранное')continue;
  if(iq&&key!=='Избранное')parent(key);
   const d=folders.get(key)||el('details'),head=el('summary'),ic=icons[key]||icons[Object.keys(icons).find(k=>k.startsWith(key+' / '))]||icons['Контроллер'];
  const img=new Image(18,18);if(ic)img.src='data:image/png;base64,'+ic[1];img.alt='';
  head.append(img,key);head.style.setProperty('--tone',colors[key]||ic?.[0]||'#aec9dd');
  if(key==='Избранное')head.classList.add('star');
  if(!folders.has(key)){d.open=opened.includes(key);d.dataset.name=key;d.append(head)}
  for(const r of rows){
   const line=el('div',null,'cmdRow'),b=el('button',r.signature||r.snippet||r.id||r.title,'signature');
   b.title=r.title;
   const pic=img.cloneNode();pic.setAttribute('aria-hidden','true');b.prepend(pic);
   const asked=el('button','?','cmdHelp'),star=el('button',fav.has(r.id)?'★':'☆','cmdStar');
   const label=fav.has(r.id)?'Убрать из избранного':'В избранное';
   star.title=label;star.setAttribute('aria-label',label+' · '+r.title);star.setAttribute('aria-pressed',String(fav.has(r.id)));
   asked.title='Справка · '+r.title;asked.setAttribute('aria-label',asked.title);
   star.onclick=()=>{const scroll=tree.scrollTop;fav.has(r.id)?fav.delete(r.id):fav.add(r.id);localStorage.setItem('rm.fav.'+mode,JSON.stringify([...fav]));render();tree.scrollTop=scroll;if(!$('help').hidden)help(r)};
   asked.onclick=()=>help(r);
   b.oncontextmenu=e=>{e.preventDefault();help(r)};
   b.onclick=e=>{
    if(e.detail>1)return;
    if(!r.snippet)return help(r);
    insert(r);if(!$('help').hidden)help(r);
    if(matchMedia('(max-width:760px),(max-height:510px) and (pointer:coarse)').matches){hidden=true;$('commands').hidden=true;hideHelp()}
   };
   line.append(b,star,asked);d.append(line)
  }
  if(!rows.length)d.append(el('small','Выбери команду и нажми «В избранное».'));
  if(!folders.has(key))tree.append(d)
 }
}
export async function display(d,view,text){
 const rf=d.kind==='roboforma',p=d.payload,code=!rf&&view==='code',zm=!rf&&platform(p.controller)==='zmrobo';
 document.body.classList.toggle('forma',rf);
 for(const b of document.querySelectorAll('#debugRobot,[data-act=debugRobot]'))b.hidden=!zm||!['python','blocks','diagram'].includes(p.kind);
 $('target').hidden=!zm;$('chooseZm').hidden=!zm;
 $('memory').hidden=!zm||!code;$('ports').disabled=!zm&&!(platform(p.controller)==='vex'&&text);
 document.body.classList.toggle('textMode',!!(code&&text));$('map').hidden=!text||!code;
 $('commands').hidden=hidden||!text||!code;
 $('overview').hidden=!visibleMap||!text||!code;
 $('foot').hidden=rf;$('split').hidden=rf;
 $('connect').disabled=rf||p.controller==='IQ1';$('toggleTree').disabled=!text||!code;
 $('uploadTop').textContent=p?.controller==='IQ1'?'В VEXcode IQ':'Загрузить';
 hideHelp();
 if(rf)return;
 if(zm)$('target').value=p.controller;
 $('binding').textContent=$('twoTab').disabled?'Контроллер — '+p.controller:'Привязка программы: '+(view==='three'?'3D':'2D')+' — '+p.controller;
 showSelection(p.controller);
 if(!code||!text)return;
 drawMap();
 $('cmdTitle').textContent='Команды '+(zm?'ZMROBO · ':'')+p.controller;
 const id=palette(p);
 if(id===mode&&Object.keys(items).length&&!id.startsWith('Vex'))return;
 mode=id;items={};$('tree').replaceChildren();
 try{
  const [data,art]=await Promise.all([fetch('catalog/'+id+'.json').then(r=>r.json()),fetch('icons.json').then(r=>r.json())]);
  if(mode===id){items=data;icons=art;render()}
 }catch{$('tree').textContent='Не удалось открыть список команд.'}
}
export function wire(getDoc,getEditor,field,mark,busy,toast){
 doc=getDoc;editor=getEditor;const memoryGrid=memory;$('gridMemory').onclick=()=>configure(true);
 const menus=[...document.querySelectorAll('#menuline details')];
 for(const d of menus)d.addEventListener('toggle',()=>{if(d.open)for(const m of menus)if(m!==d)m.open=false});
 document.addEventListener('click',e=>{if(!e.target.closest('#menuline summary'))for(const m of menus)m.open=false});
 document.addEventListener('keydown',e=>{if(e.key==='Escape')for(const m of menus)m.open=false});
 for(const b of document.querySelectorAll('[data-act]'))b.onclick=()=>$(b.dataset.act).click();
 $('chooseZm').onclick=()=>{const t=$('target');t.focus();try{t.showPicker()}catch{}};
 $('toggleTree').onclick=$('hideTree').onclick=()=>{hidden=!hidden;$('commands').hidden=hidden;hideHelp();if(!hidden)preview()};
 $('hideHelp').onclick=hideHelp;
 $('basicList').onclick=()=>{basic=!basic;localStorage.setItem('rm.basic',basic?'yes':'no');render()};
 $('toggleOut').onclick=()=>{$('out').open=!$('out').open};
 $('split').onpointerdown=e=>{const s=$('split');s.setPointerCapture(e.pointerId);$('out').open=true;s.onpointermove=m=>{$('console').style.height=Math.max(50,innerHeight-m.clientY-54)+'px'};s.onlostpointercapture=()=>s.onpointermove=null};
 $('map').onclick=()=>{visibleMap=!visibleMap;$('overview').hidden=!visibleMap;drawMap()};
 $('code').addEventListener('input',()=>requestAnimationFrame(drawMap));
 $('overview').onclick=e=>{const ed=editor(),n=ed.state.doc.lines;ed.dispatch({selection:{anchor:ed.state.doc.line(Math.min(n,Math.floor(e.offsetY/e.target.clientHeight*Math.max(n,175))+1)).from},scrollIntoView:true});ed.focus()};
 function configure(memory){
  if(busy()){toast('Сначала останови программу.');return}
  if(memory)return memoryGrid();if(platform(doc().payload.controller)==='vex')return iqSetup(doc().payload,editor(),()=>{mark();render()});
  const keys=memory?['cells']:['left','right','lightL','lightR','sonar'];
  const dialog=$('config');$('controls').replaceChildren();$('configTitle').textContent=memory?'Ячейки памяти':'Настроить порты';$('configError').textContent='';
  for(const key of keys){
   const label=$(key).parentElement.cloneNode(true),copy=label.querySelector('#'+key);copy.id='cfg'+key;copy.value=$(key).value;$('controls').append(label)
  }
  $('acceptConfig').onclick=()=>{
   const before=keys.map(k=>$(k).value);keys.forEach(k=>$(k).value=$('cfg'+k).value);
   try{field.update();doc().payload.fieldEdited=true;mark();dialog.close()}
   catch(e){keys.forEach((k,i)=>$(k).value=before[i]);$('configError').textContent=e.message}
  };
  $('cancelConfig').onclick=()=>dialog.close();dialog.showModal()
 }
 $('ports').onclick=()=>configure(false);$('memory').onclick=()=>configure(true)
}

function preview(){
 const v=editor();if(!v)return;const pos=v.state.selection.main.head,l=v.state.doc.lineAt(pos);
 const row=$('whereInsert');row.replaceChildren(tag('small','Строка '+l.number+' · позиция '+(pos-l.from+1)));
 const code=tag('code');code.append(v.state.sliceDoc(Math.max(l.from,pos-25),pos),tag('mark','│'),v.state.sliceDoc(pos,Math.min(l.to,pos+18)));row.append(code);code.scrollLeft=Math.max(0,code.querySelector('mark').offsetLeft-code.clientWidth*.68)
}
function historyAction(back){
 const v=document.body.dataset.view;
 if(document.body.classList.contains('forma')){
  const f=$('visual').contentDocument;const matches=[...f.querySelectorAll('[data-act='+(back?'undo':'redo')+']')];(matches.find(b=>b.getClientRects().length)||matches[0])?.click();
 }else if(v==='two')window.dispatchEvent(new CustomEvent('rmFieldUndo',{detail:back}));
 else if(v==='three')$('three').contentDocument.getElementById(back?'undoField':'redoField')?.click();
 else if(editor())editor().rmHistory(back);
 else{
  const w=$('visual').contentWindow,ws=w.RoboMostEditor?.workspace;
  if(ws?.undo)ws.undo(!back);else w.document.getElementById(back?'undo':'redo')?.click()
 }
}
const where=tag('section',null,'insertPreview');where.id='whereInsert';$('basicList').before(where);
window.addEventListener('rmcursor',()=>{if(!$('commands').hidden&&document.body.classList.contains('compact'))preview()});
for(const id of ['goUndo','goRedo','moreIndent','lessIndent','mobileCommands']){
 const b=$(id);b.onmousedown=e=>e.preventDefault();
 // A quick tap after panning or drawing can lose its compatibility click.
 // Handle a completed tap once and keep the text keyboard focused.
 let tap=null;
 b.addEventListener('touchstart',e=>{tap=e.touches.length===1?e.touches[0]:null},{passive:true});
 b.addEventListener('touchmove',e=>{
  const t=e.touches[0];
  if(tap&&(e.touches.length!==1||Math.hypot(t.clientX-tap.clientX,t.clientY-tap.clientY)>12))tap=null
 },{passive:true});
 b.addEventListener('touchcancel',()=>{tap=null});
 b.addEventListener('touchend',e=>{
  const first=tap,t=e.changedTouches[0];tap=null;
  if(!first||!e.cancelable||e.touches.length||t.identifier!==first.identifier||!b.contains(document.elementFromPoint(t.clientX,t.clientY)))return;
  e.preventDefault();b.click()
 },{passive:false});
 b.onclick=()=>{if(id==='mobileCommands'){$('toggleTree').click();return}
 if(id.startsWith('go'))historyAction(id==='goUndo');else{editor()?.rmIndent(id==='lessIndent');editor()?.focus()}}
}
function resizeMobile(){
 const viewport=window.visualViewport;
 if(!viewport)return;
 const keyboard=document.body.classList.contains('compact')&&innerHeight-viewport.height>110&&viewport.scale===1;
 document.body.classList.toggle('keyboard',keyboard);
 document.body.style.setProperty('--visH',Math.round(viewport.height)+'px');
 if(keyboard&&viewport.offsetTop>0&&document.activeElement?.closest('#code'))window.scrollTo(0,0)
}
window.visualViewport?.addEventListener('resize',resizeMobile);resizeMobile()

