// Mobile layout keeps the original simulator and editor instances alive.
const $=id=>document.getElementById(id);
const small=matchMedia('(max-width:760px),(max-height:520px) and (pointer:coarse)');
const dock=document.createElement('nav');dock.id='mobileDock';dock.setAttribute('aria-label','Панели редактора');
$('studio').after(dock);

function size(){document.body.classList.toggle('compact',small.matches);refresh()}
function selectedBlock(w){
 const b=w.Blockly?.selected,ws=w.RoboMostEditor?.workspace;
 return ws && b?.workspace===ws && !b.isInFlyout && !b.isShadow?.() && b.isDeletable?.() && b.getSvgRoot && !b.isInsertionMarker?.() ? b : null
}
function updateTrash(){
 const b=dock.querySelector('#deleteVisual');if(!b)return;
 const w=$('visual').contentWindow,api=w.RoboMostEditor;
 const label=api?.workspace?(selectedBlock(w)?'Удалить блок':''):api?.deleteLabel?.();
 b.disabled=!label||!['','inspect'].includes(currentPanel);
 b.title=label||'Удалить выделение';b.setAttribute('aria-label',b.title)
}
function deleteVisual(){
 const w=$('visual').contentWindow,api=w.RoboMostEditor;
 if(!small.matches||!api||$('visual').hidden||!['','inspect'].includes(currentPanel))return;
 if(api.workspace){
  const block=selectedBlock(w),lib=w.Blockly;
  if(!block||api.workspace.isDragging?.())return;
  // Match the native menu, including procedure checks and undo grouping.
  const option=lib.ContextMenu.blockDeleteOption(block),items=[option];
  block.customContextMenu?.(items);
  if(!option.enabled||!items.includes(option))return;
  lib.hideChaff();
  try{option.callback()}finally{lib.Events.setGroup(false)}
 }else if(api.deleteLabel?.()){
  api.removeSelected();
  if(currentPanel==='inspect')select('')
 }
 updateTrash()
}
function addTrash(doc){
 const btn=document.createElement('button');
 btn.id='deleteVisual';btn.type='button';btn.onclick=deleteVisual;
 btn.innerHTML='<svg viewBox="0 0 24 24" width="21" height="21" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M3 6h18M9 6V3h6v3M5 6l1 14q0 1 1 1h10q1 0 1-1l1-14M10 10v7m4-7v7"/></svg>';
 dock.append(btn);
 if(!doc.documentElement.hasAttribute('data-rm-trash')){
  doc.documentElement.setAttribute('data-rm-trash','');
  doc.addEventListener('rm-selection',updateTrash);
  doc.defaultView.RoboMostEditor?.workspace?.addChangeListener(updateTrash)
 }
 updateTrash()
}
function frame(f){
 const doc=f.contentDocument;
 if(!doc||!doc.body||doc.URL==='about:blank')return;
 if(!doc.getElementById('touch-css')){
  const link=doc.createElement('link');link.id='touch-css';link.rel='stylesheet';link.href=new URL('touch.css',location.href);doc.head.append(link);
  doc.addEventListener('click',e=>{
   if(!small.matches)return;
   if(e.target.closest('#fieldTools button')){doc.documentElement.dataset.fieldEdit='yes';const back=dock.querySelector('[data-panel=""]');if(back)back.textContent='Готово'}
   if(e.target.closest('.palette-command,#closeCode,#fieldTools button,#polygons,#openBound'))select('');
   if(e.target.closest('#toggleCode')&&doc.getElementById('diagramSidebar'))requestAnimationFrame(()=>{
    select(doc.getElementById('codePanel').hidden?'':'inspect')
   })
  });
 }
 doc.documentElement.classList.toggle('compact',small.matches);
}
let currentPanel='';
function select(name){
 currentPanel=name;
 const d=document.body;d.dataset.drawer=name;
 for(const f of [$('three'),$('visual')]){
  const doc=f.contentDocument;
  if(doc?.documentElement){doc.documentElement.dataset.drawer=name;
   if(doc.getElementById('editorDockBody')&&name==='tools'){
    const toggle=doc.getElementById('toggleEditor');
    if(toggle&&doc.getElementById('editorDockBody').getClientRects().length===0)toggle.click()
   }
  }
 }
 for(const b of dock.querySelectorAll('button[data-panel]'))b.setAttribute('aria-pressed',String(b.dataset.panel===name));
 updateTrash();
}
function refresh(){
 const body=document.body,view=body.dataset.view,form=body.classList.contains('forma'),front=body.classList.contains('front');
 for(const f of [$('three'),$('visual')])frame(f);
 dock.replaceChildren();select('');
 if(!small.matches||front||form)return;
 const add=(title,key,fn)=>{const b=document.createElement('button');b.textContent=title;b.dataset.panel=key;b.onclick=fn||(()=>select(currentPanel===key?'':key));dock.append(b)};
 if(view==='three'){
  const root=$('three').contentDocument?.documentElement;
  add(root?.hasAttribute('data-field-edit')?'Готово':'Сцена','',e=>{root?.removeAttribute('data-field-edit');e.currentTarget.textContent='Сцена';select('')});add('Инструменты','tools');add('Робот','robot')
 }else if(view==='two'){
  add('Поле','');add('Трассы','courses');add('Рисовать','brush');add('Робот','field');add('Вписать','fit',()=>{$('fit2').click();select('')})
 }else if(view==='code'&&!$('visual').hidden){
  const doc=$('visual').contentDocument;
  if(doc?.getElementById('diagramSidebar')){
   add('Схема','');add('Команды','palette');add('Свойства','inspect',()=>{
    if(!doc.getElementById('codePanel').hidden)doc.getElementById('closeCode').click();
    select(currentPanel==='inspect'?'':'inspect')
   });
   add('Вписать','fit',()=>{select('');doc.getElementById('fit').click()})
  }else if(doc?.getElementById('workspace')){
   add('Блоки','',()=>{if(doc.getElementById('toggleCode')?.getAttribute('aria-pressed')==='true')doc.getElementById('toggleCode').click();select('')});
   add('Команды','library',()=>{
     if(doc.getElementById('toggleCode')?.getAttribute('aria-pressed')==='true')doc.getElementById('toggleCode').click();
     select(currentPanel==='library'?'':'library')
   });
   if(doc.getElementById('toggleCode'))add('Код','code',()=>{doc.getElementById('toggleCode').click();select(doc.getElementById('toggleCode').getAttribute('aria-pressed')==='true'?'code':'')})
  }
  if(doc?.defaultView?.RoboMostEditor)addTrash(doc)
 }else if(view==='code'){
  add('Команды','commands',()=>$('toggleTree').click());add('Сохранить','save',()=>$('save').click());
  add('Справка','help',()=>$('guide').click())
 }
 select('');
}
for(const f of [$('three'),$('visual')])f.addEventListener('load',refresh);
new MutationObserver(refresh).observe(document.body,{attributes:true,attributeFilter:['data-view','class']});
small.addEventListener('change',size);size();

// Pinch and drag the field without changing the saved starting point.
const paper=$('paper'),canvas=$('canvas'),points=new Map();
let z=1,tx=0,ty=0,drag=null,denyClick=false;
function zoom(){
 const bx=paper.clientWidth*(z-1)/2,by=paper.clientHeight*(z-1)/2;
 tx=Math.max(-bx,Math.min(bx,tx));ty=Math.max(-by,Math.min(by,ty));
 canvas.style.transform=z===1?'':'translate('+tx+'px,'+ty+'px) scale('+z+')'
}
function resetZoom(){points.clear();drag=null;z=1;tx=ty=0;zoom()}
function pair(){
 const [a,b=a]=[...points.values()],r=paper.getBoundingClientRect();
 return {x:(a.x+b.x-r.left-r.right)/2,y:(a.y+b.y-r.top-r.bottom)/2,d:Math.hypot(a.x-b.x,a.y-b.y),z,tx,ty}
}
paper.addEventListener('pointerdown',e=>{
 if((!small.matches&&z<=1)||e.target!==canvas||e.button!==0)return;
 if(!points.size)denyClick=false;
 canvas.setPointerCapture(e.pointerId);
 points.set(e.pointerId,{x:e.clientX,y:e.clientY});if(points.size>1)denyClick=true;
 drag=pair()
});
paper.addEventListener('pointermove',e=>{
 if(!points.has(e.pointerId)||!drag)return;
 points.set(e.pointerId,{x:e.clientX,y:e.clientY});const v=pair();
 if(!denyClick&&Math.hypot(v.x-drag.x,v.y-drag.y)<6)return;
 denyClick=true;
 z=Math.max(1,Math.min(5,drag.z*(drag.d>0?v.d/drag.d:1)));
 tx=v.x-(drag.x-drag.tx)*z/drag.z;ty=v.y-(drag.y-drag.ty)*z/drag.z;zoom()
});
for(const event of ['pointerup','pointercancel','lostpointercapture'])paper.addEventListener(event,e=>{
 if(points.delete(e.pointerId))drag=points.size?pair():null
});
canvas.addEventListener('click',e=>{if(denyClick){e.stopImmediatePropagation();denyClick=false}},true);
for(const [id,title] of [['reset','click'],['field','change'],['home','click']])$(id).addEventListener(title,resetZoom);
small.addEventListener('change',resetZoom);
window.addEventListener('rmFit',resetZoom);
canvas.addEventListener('wheel',e=>{if(!e.deltaY)return;e.preventDefault();z=Math.max(1,Math.min(5,z*Math.exp(-e.deltaY/500)));zoom()},{passive:false});

