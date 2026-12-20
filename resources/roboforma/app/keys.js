'use strict';
const RFKeys=(()=>{
 const entries=[
 ['KeyW','Поворот X −','rotate'],['KeyS','Поворот X +','rotate'],['KeyA','Поворот Y +','rotate'],['KeyD','Поворот Y −','rotate'],['KeyQ','Поворот Z +','rotate'],['KeyE','Поворот Z −','rotate'],
 ['ArrowUp','Переместить вверх','rotate'],['ArrowDown','Переместить вниз','rotate'],['ArrowLeft','Переместить влево','rotate'],['ArrowRight','Переместить вправо','rotate'],['PageUp','Поднять','rotate'],['PageDown','Опустить','rotate'],
 ['KeyW','Провод без выделения','empty'],['KeyR','Поворот на заданный угол','edit'],['KeyF','Вся модель','edit'],['KeyH','Скрыть','edit'],['KeyV','Выделение','edit'],['KeyM','Перемещение','edit'],['KeyC','Соединение','edit'],['Tab','Сменить ось','edit'],['Enter','Установить деталь','edit'],['Delete','Удалить','edit'],['Backspace','Удалить (вторая клавиша)','edit'],
 ['Ctrl+KeyG','Группа','edit'],['Ctrl+KeyA','Выделить всё','edit'],['Ctrl+KeyC','Копировать','edit'],['Ctrl+KeyV','Вставить','edit'],['Ctrl+KeyD','Дублировать','edit'],
 ['Ctrl+KeyN','Новый проект'],['Ctrl+KeyO','Открыть'],['Ctrl+KeyS','Сохранить'],['Ctrl+KeyP','Печать'],['Ctrl+KeyZ','Отменить'],['Ctrl+KeyY','Повторить'],['Ctrl+Shift+KeyZ','Повторить (вторая клавиша)'],['F1','Справка'],['Escape','Отмена действия'],
 ['ArrowLeft','Предыдущий шаг','guide'],['ArrowRight','Следующий шаг','guide'],
 ['Enter','Сохранить провод','wire'],['Delete','Удалить точку или провод','wire'],['Backspace','Убрать последнюю точку','wire'],
 ['Enter','Завершить ремень','belt'],['Backspace','Шаг назад для ремня','belt'],['Delete','Убрать точку ремня','belt']
 ].map(([key,title,scope='all'])=>({key,title,scope,id:scope+'-'+key}));
 const pref='roboforma.shortcuts.1';
 let map={},target=null;
 try{const data=JSON.parse(localStorage.getItem(pref));for(const e of entries)if(typeof data?.[e.id]==='string'&&data[e.id].length<60)map[e.id]=data[e.id]}catch{}
 const current=e=>map[e.id]??e.key;
 const code=(e,shift=true)=>[e.ctrlKey||e.metaKey?'Ctrl':'',e.altKey?'Alt':'',shift&&e.shiftKey?'Shift':'',e.code].filter(Boolean).join('+');
 const label=k=>k.replace(/Key([A-Z])/g,'$1').replace('ArrowUp','↑').replace('ArrowDown','↓').replace('ArrowLeft','←').replace('ArrowRight','→')||'—';
 function translate(e,s){
  if(e.rfTouch||e.defaultPrevented&&e.isComposing)return e;
  const context=s.belt?'belt':s.wire?'wire':s.mode!=='edit'?'guide':s.drag||s.selected?'rotate':'empty';
  const relevant=[context,'all'];if(context==='empty'||context==='rotate')relevant.push('edit');
  const valid=entries.filter(a=>relevant.includes(a.scope));
  let item=valid.find(a=>current(a)===code(e));
  let precise=false;
  if(!item&&e.shiftKey){item=valid.find(a=>current(a)===code(e,false)&&(a.scope==='rotate'||a.key==='KeyR'));precise=true}
  if(!item)return ['ShiftLeft','ShiftRight'].includes(e.code)?e:null;
  e.preventDefault();e.stopPropagation();
  return {code:item.key.split('+').pop(),ctrlKey:item.key.includes('Ctrl+'),shiftKey:precise||item.key.includes('Shift+'),repeat:e.repeat,preventDefault:()=>e.preventDefault(),stopPropagation:()=>e.stopPropagation()};
 }
 const dlg=document.createElement('dialog');dlg.id='rfkeys';document.body.appendChild(dlg);
 const english={"Поворот X −": "Rotate X −", "Поворот X +": "Rotate X +", "Поворот Y +": "Rotate Y +", "Поворот Y −": "Rotate Y −", "Поворот Z +": "Rotate Z +", "Поворот Z −": "Rotate Z −", "Переместить вверх": "Move up", "Переместить вниз": "Move down", "Переместить влево": "Move left", "Переместить вправо": "Move right", "Поднять": "Raise", "Опустить": "Lower", "Провод без выделения": "Wire (no selection)", "Поворот на заданный угол": "Rotate by angle", "Вся модель": "Fit model", "Скрыть": "Hide", "Выделение": "Select", "Перемещение": "Move", "Соединение": "Connect", "Сменить ось": "Change axis", "Установить деталь": "Place part", "Удалить": "Delete", "Удалить (вторая клавиша)": "Delete (alternate)", "Группа": "Group", "Выделить всё": "Select all", "Копировать": "Copy", "Вставить": "Paste", "Дублировать": "Duplicate", "Новый проект": "New project", "Открыть": "Open", "Сохранить": "Save", "Печать": "Print", "Отменить": "Undo", "Повторить": "Redo", "Повторить (вторая клавиша)": "Redo (alternate)", "Справка": "Help", "Отмена действия": "Cancel action", "Предыдущий шаг": "Previous step", "Следующий шаг": "Next step", "Сохранить провод": "Save wire", "Удалить точку или провод": "Delete point or wire", "Убрать последнюю точку": "Undo last point", "Завершить ремень": "Complete belt", "Шаг назад для ремня": "Step back", "Убрать точку ремня": "Remove point or belt", "Горячие клавиши": "Keyboard shortcuts", "Вращать стрелками": "Rotate with arrows", "Сбросить всё": "Reset all", "Готово": "Done", "Нажмите…": "Press a key…", "Нажмите на сочетание и задайте новое. Shift при перемещении даёт точный шаг.": "Select a shortcut and press a new combination. Hold Shift to move in small steps."};
 const tr=t=>document.documentElement.lang==='en'?(english[t]||t):t;
 const make=(tag,txt,fn)=>{const a=document.createElement(tag);a.textContent=tr(txt);if(fn)a.onclick=fn;return a};
 const overlap=(a,b)=>a.scope===b.scope||[a.scope,b.scope].includes('all')||[a.scope,b.scope].includes('edit')&&[a.scope,b.scope].some(x=>['empty','rotate'].includes(x));
 function save(){try{localStorage.setItem(pref,JSON.stringify(map))}catch{}refresh();draw()}
 function assign(a,k){
  const b=k&&entries.find(b=>b!==a&&overlap(a,b)&&current(b)===k);
  if(b){
   const answer=prompt(document.documentElement.lang==='en'?'Used for '+tr(b.title)+'. 1 = swap, 2 = replace. Cancel to keep both.':'Занято командой «'+b.title+'». 1 — обменять, 2 — заменить. Отмена сохраняет обе команды.','1');
   if(!['1','2'].includes(answer))return;
   map[b.id]=answer==='1'?current(a):'';
  }
  map[a.id]=k;target=null;save()
 }
 function refresh(){
  const settings=document.getElementById('hotkeySettings');settings.title=tr('Горячие клавиши');settings.setAttribute('aria-label',settings.title);
  for(const [act,key] of Object.entries({save:'Ctrl+KeyS',open:'Ctrl+KeyO',undo:'Ctrl+KeyZ',redo:'Ctrl+KeyY',print:'Ctrl+KeyP',help:'F1',hide:'KeyH',move:'KeyM',link:'KeyC',select:'KeyV'})){
   const a=entries.find(x=>x.key===key);for(const el of document.querySelectorAll('[data-act="'+act+'"]')){
    el.dataset.baseTip??=el.title.replace(/\s*\((Ctrl.*?|[A-Z]|F1)\)$/,'');
    el.title=el.dataset.baseTip+' · '+label(current(a));
   }
  }
 }
 function draw(){
  const y=dlg.scrollTop;dlg.replaceChildren();
  const top=make('div','');top.className='rkh';top.append(make('strong','Горячие клавиши'),make('button','Вращать стрелками',()=>{
   const saved={...map};
   for(const a of entries.filter(a=>a.scope==='rotate'))map[a.id]=({'KeyW':'ArrowUp','KeyA':'ArrowLeft','KeyS':'ArrowDown','KeyD':'ArrowRight','ArrowUp':'KeyW','ArrowLeft':'KeyA','ArrowDown':'KeyS','ArrowRight':'KeyD'})[a.key]||a.key;
   if(entries.some(a=>a.scope==='rotate'&&entries.some(b=>a!==b&&overlap(a,b)&&current(b)===current(a)))){map=saved;alert(document.documentElement.lang==='en'?'Resolve conflicting keys before using the preset.':'Сначала освободите занятые клавиши для поворота.');return}
   target=null;save()
  }),make('button','Сбросить всё',()=>{map={};target=null;save()}),make('button','Готово',()=>dlg.close()));dlg.append(top);
  dlg.append(make('p','Нажмите на сочетание и задайте новое. Shift при перемещении даёт точный шаг.'));
  for(const a of entries){
   let row=make('div','');row.className='rkr';
   row.append(make('span',a.title),make('button',target===a?'Нажмите…':label(current(a)),()=>{target=a;draw()}),make('button','×',()=>assign(a,'')),make('button','↺',()=>assign(a,a.key)));dlg.append(row)
  }dlg.scrollTop=y
 }
 document.getElementById('hotkeySettings').onclick=()=>{target=null;draw();dlg.showModal()};
 window.addEventListener('keydown',e=>{
  if(!dlg.open)return;e.stopImmediatePropagation();
  if(!target)return;
  e.preventDefault();
  if(e.code==='Escape'){target=null;draw();return}
  if(!e.repeat&&!/^(Shift|Control|Alt|Meta)(Left|Right)$/.test(e.code))assign(target,code(e))
 },true);
 new MutationObserver(refresh).observe(document.documentElement,{attributes:true,attributeFilter:['lang']});queueMicrotask(refresh);
 return {translate,refresh}
})();
