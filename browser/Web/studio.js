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
 $('basicList').textContent=basic?'Показать все команды':'Только основные команды';
 for(const [key,rows] of Object.entries(items)){
  const group=key.split(' / ')[0];
  if(!groups.has(group))groups.set(group,[]);
  for(const row of rows){
   if(fav.has(row.id))groups.get('Избранное').push(row);
   if(!basic||row.basic)groups.get(group).push(row)
  }
 }
 const colors={'Избранное':'#ffc559','Контроллер':'#d7e982','Моторы':'#ffb451','Датчики':'#63d9a6','Экран':'#92baff','Сервоприводы':'#ffad43','Bluetooth':'#59d2d7','Звуки':'#ff9bce','Матричный экран':'#8cbdff','Исполнительные устройства':'#adc0d3','Радиосвязь':'#5bd1da','IoT':'#5bd1da','Колёсная база':'#ffb451','Циклы, условия и функции':'#d79be4'};
 const order=Object.keys(colors),rank=k=>order.includes(k)?order.indexOf(k):100;
 const opened=[...tree.querySelectorAll('details[open]')].map(e=>e.dataset.name);
 tree.replaceChildren();
 for(const [key,rows] of [...groups].sort(([a],[b])=>rank(a)-rank(b))){
  if(!rows.length&&key!=='Избранное')continue;
  const d=el('details'),head=el('summary'),ic=icons[key]||icons[Object.keys(icons).find(k=>k.startsWith(key+' / '))]||icons['Контроллер'];
  const img=new Image(18,18);if(ic)img.src='data:image/png;base64,'+ic[1];img.alt='';
  head.append(img,key);head.style.setProperty('--tone',colors[key]||ic?.[0]||'#aec9dd');
  if(key==='Избранное')head.classList.add('star');
  d.open=opened.includes(key);d.dataset.name=key;d.append(head);
  for(const r of rows){
   const b=el('button',r.title);b.title=r.signature||r.title;
   b.onclick=()=>{clearTimeout(helpDelay);helpDelay=setTimeout(()=>{if(b.isConnected)help(r)},260)};
   b.ondblclick=()=>{clearTimeout(helpDelay);insert(r);help(r)};
   b.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();insert(r)}};d.append(b)
  }
  if(!rows.length)d.append(el('small','Выбери команду и нажми «В избранное».'));
  tree.append(d)
 }
}
export async function display(d,view,text){
 const rf=d.kind==='roboforma',p=d.payload,code=!rf&&view==='code',zm=!rf&&platform(p.controller)==='zmrobo';
 document.body.classList.toggle('forma',rf);
 $('target').hidden=$('chooseZm').hidden=!zm||!code;
 $('memory').hidden=!zm||!code;$('ports').disabled=!zm;$('map').hidden=!text||!code;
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
 if(id===mode&&Object.keys(items).length)return;
 mode=id;items={};$('tree').replaceChildren();
 try{
  const [data,art]=await Promise.all([fetch('catalog/'+id+'.json').then(r=>r.json()),fetch('icons.json').then(r=>r.json())]);
  if(mode===id){items=data;icons=art;render()}
 }catch{$('tree').textContent='Не удалось открыть список команд.'}
}
export function wire(getDoc,getEditor,field,mark,busy,toast){
 doc=getDoc;editor=getEditor;
 const menus=[...document.querySelectorAll('#menuline details')];
 for(const d of menus)d.addEventListener('toggle',()=>{if(d.open)for(const m of menus)if(m!==d)m.open=false});
 document.addEventListener('click',e=>{if(!e.target.closest('#menuline summary'))for(const m of menus)m.open=false});
 document.addEventListener('keydown',e=>{if(e.key==='Escape')for(const m of menus)m.open=false});
 for(const b of document.querySelectorAll('[data-act]'))b.onclick=()=>$(b.dataset.act).click();
 $('chooseZm').onclick=()=>{const t=$('target');t.focus();try{t.showPicker()}catch{}};
 $('toggleTree').onclick=$('hideTree').onclick=()=>{hidden=!hidden;$('commands').hidden=hidden;hideHelp()};
 $('hideHelp').onclick=hideHelp;
 $('basicList').onclick=()=>{basic=!basic;localStorage.setItem('rm.basic',basic?'yes':'no');render()};
 $('toggleOut').onclick=()=>{$('out').open=!$('out').open};
 $('split').onpointerdown=e=>{const s=$('split');s.setPointerCapture(e.pointerId);$('out').open=true;s.onpointermove=m=>{$('console').style.height=Math.max(50,innerHeight-m.clientY-54)+'px'};s.onlostpointercapture=()=>s.onpointermove=null};
 $('map').onclick=()=>{visibleMap=!visibleMap;$('overview').hidden=!visibleMap;drawMap()};
 $('code').addEventListener('input',()=>requestAnimationFrame(drawMap));
 $('overview').onclick=e=>{const ed=editor(),n=ed.state.doc.lines;ed.dispatch({selection:{anchor:ed.state.doc.line(Math.min(n,Math.floor(e.offsetY/e.target.clientHeight*Math.max(n,175))+1)).from},scrollIntoView:true});ed.focus()};
 function configure(memory){
  if(busy()){toast('Сначала останови программу.');return}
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
