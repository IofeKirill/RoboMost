/* Browser-only touch adapter for RoboForma. No project data or native app hooks. */
(() => {
 'use strict';
 if (!matchMedia('(pointer:coarse)').matches &&
     (!navigator.maxTouchPoints || matchMedia('(hover:hover) and (pointer:fine)').matches)) return;
 const doc=document, html=doc.documentElement, id=s=>doc.getElementById(s);
 const work=id('work'), dock=id('rf-dock'), view=id('viewport'), toolbar=id('toolbar');
 if (!dock || !work || !view || typeof down3D!=='function') return;
 const words={
 ru:['Ещё','Инструменты','Закрыть','Поставить','Отмена','Точный сдвиг','Выбрать несколько','Жесты','Одним пальцем вращай модель, двумя перемещай и меняй масштаб.','Коснись детали для выбора. Удерживай, чтобы открыть меню. Для перемещения потяни выбранную деталь.','Выбери деталь в каталоге. Коснись нужного места или двигай деталь пальцем за любую точку поля. Поверни по осям и нажми ✓.','Поворот','Язык','Сдвиг','Готово','Повернуть вид','Коснись поля или перетащи деталь','Потяни для поворота вида','Шаг 0,1 мм'],
 en:['More','Tools','Close','Place','Cancel','Fine movement','Select multiple','Gestures','Drag with one finger to orbit. Use two fingers to pan and pinch to zoom.','Tap a part to select it. Hold for its menu. Drag the selected part to move it.','Pick a part. Tap its destination or drag anywhere on the canvas. Rotate as needed and tap ✓.','Rotate','Language','Move','Done','Orbit view','Tap the canvas or drag to position','Drag to orbit','0.1 mm step'],
 be:['Яшчэ','Інструменты','Закрыць','Паставіць','Скасаваць','Дакладны зрух','Выбраць некалькі','Жэсты','Адным пальцам паварочвай мадэль, двума перамяшчай і змяняй маштаб.','Крані дэталь для выбару. Утрымлівай, каб адкрыць меню. Пацягні выбраную дэталь, каб перамясціць яе.','Выберы дэталь. Крані патрэбнае месца або цягні ў любым месцы поля. Павярні па восях і націсні ✓.','Паварот','Мова','Зрух','Гатова','Павярнуць выгляд','Крані поле або перацягні дэталь','Пацягні для павароту','Крок 0,1 мм'],
 kk:['Тағы','Құралдар','Жабу','Орнату','Бас тарту','Дәл жылжыту','Бірнешеуін таңдау','Қимылдар','Бір саусақпен үлгіні бұр. Екі саусақпен көріністі жылжыт немесе масштабты өзгерт.','Бөлшекті түртіп таңда. Мәзірді ашу үшін басып тұр. Таңдалған бөлшекті сүйреп жылжыт.','Бөлшекті таңда. Қажетті жерді түрт немесе алаңның кез келген жерінен сүйре. Бұр да, ✓ түймесін бас.','Бұру','Тіл','Жылжыту','Дайын','Көріністі бұру','Алаңды түрт немесе бөлшекті сүйре','Бұру үшін сүйре','0,1 мм қадам'],
 'zh-Hans':['更多','工具','关闭','放置','取消','微调','多选','手势','单指拖动以旋转视角，双指拖动以平移，双指捏合或张开以缩放。','点按零件进行选择，长按打开菜单，拖动已选零件可以移动它。','选择零件，点按目标位置或在画布任意位置拖动。调整旋转角度后点按 ✓。','旋转','语言','移动','完成','旋转视角','点按画布或拖动零件','拖动以旋转视角','步长 0.1 毫米']
 };
 const t=i=>(words[html.lang]||words.ru)[i];
 const paths={
 parts:'M3 4h7v7H3z M14 4h7v7h-7z M3 15h7v6H3z M14 15h7v6h-7z',
 model:'M12 2 3 7v10l9 5 9-5V7z M3 7l9 5 9-5 M12 12v10',
 steps:'M8 5h13M8 12h13M8 19h13 M3 5h.2M3 12h.2M3 19h.2',
 more:'M4 12h.2M12 12h.2M20 12h.2',close:'M6 6l12 12M6 18 18 6',
 yes:'M4 12l5 5L20 6',fine:'M2 12h20M12 2v20M2 12l3-3M2 12l3 3M22 12l-3-3M22 12l-3 3M12 2 9 5M12 2l3 3M12 22l-3-3M12 22l3-3',
 multi:'M3 3h12v5M3 3v12h5M9 9h12v12H9z M12 15l2 2 4-4',
 orbit:'M7 6a9 9 0 1 1-3 5 M2 6h5V1 M12 9a3 3 0 1 0 .1 0z',
 rot:'M4 10a8 8 0 1 1 2 8M4 4v6h6'
 };
 function icon(k){
  const s=doc.createElementNS('http://www.w3.org/2000/svg','svg');
  s.setAttribute('viewBox','0 0 24 24');s.setAttribute('aria-hidden','true');
  s.innerHTML='<path d="'+paths[k]+'" fill="none" stroke="currentColor" stroke-width="'+(k==='more'?4:1.9)+'" stroke-linecap="round" stroke-linejoin="round"/>';return s;
 }
 function make(tag,host,cls=''){let el=doc.createElement(tag);el.className=cls;host.append(el);return el}
 function button(host,label,ico,fn,visible=false){
  let b=make('button',host);b.type='button';b.title=label;b.setAttribute('aria-label',label);
  if(ico)b.append(icon(ico));if(!ico||visible)b.append(label);
  b.addEventListener('click',()=>safe(fn));return b
 }
 function pressed(b,on){b.setAttribute('aria-pressed',String(!!on))}
 const q=sel=>doc.querySelector(sel);
 const model=()=>{if(work.dataset.tray&&work.dataset.tray!=='model')dock.querySelector('[data-panel=model]').click()};
 const more=button(toolbar,t(0),'more',openTools);more.id='mt-more';
 const guideMore=button(id('guidebar'),t(0),'more',openTools);guideMore.id='mt-guide-more';
 const tools=make('dialog',doc.body);tools.id='mt-tools';
 const shade=make('button',work);shade.id='mt-shade';shade.onclick=model;
 const strip=make('div',view);strip.id='mt-strip';strip.hidden=true;
 const tips=make('button',view);tips.id='mt-hint';tips.onclick=()=>openTools(true);
 let precise=false,fine=false,orbit=false,multi=false,oldDraft=null,signature='',raf=0;
 function dockIcons(){
  const first=dock.firstElementChild;
  if(mode==='guide'&&first.lastChild?.nodeType===3&&first.lastChild.data!==({ru:'Шаги',en:'Steps',be:'Крокі',kk:'Қадамдар','zh-Hans':'步骤'})[html.lang]){
   first.lastChild.data=({ru:'Шаги',en:'Steps',be:'Крокі',kk:'Қадамдар','zh-Hans':'步骤'})[html.lang]||'Steps'
  }
  for(const b of dock.children)if(!b.querySelector('svg'))b.prepend(icon(b.dataset.panel));
 }
 new MutationObserver(dockIcons).observe(dock,{childList:true,subtree:true});dockIcons();
 function proxy(host,src,compact=false){
  const name=src.textContent.trim()||src.title.split(' · ')[0];
  const b=button(host,name,null,()=>{tools.close();src.click();queue()});
  const svg=src.querySelector('svg');
  if(svg){if(compact)b.textContent='';b.prepend(svg.cloneNode(true))}
  b.disabled=src.disabled;
  if(src.matches('[data-flag],[data-tool]'))pressed(b,src.classList.contains('active'));
  return b
 }
 function openTools(help=false){
  tools.replaceChildren();
  const head=make('div',tools,'mt-head');make('h3',head).textContent=t(help?7:1);
  button(head,t(2),'close',()=>tools.close());
  const grid=make('div',tools,'mt-grid');
  if(!help){
   if(mode!=='edit'){
    const selector=mode==='page'?'#paperTools button,#guidebar [data-act="text"],#guidebar [data-act="print"]':'#guidebar [data-flag],#guidebar [data-act="camera"],#guidebar [data-act="text"],#guidebar [data-act="print"]';
    for(const b of doc.querySelectorAll(selector))if(!b.offsetWidth)proxy(grid,b)
   }else{
   for(const b of toolbar.querySelectorAll('button')){
    if(b!==more&&(!b.offsetWidth||b.matches('[data-tool],[data-flag]')))proxy(grid,b)
   }
   const m=button(grid,t(6),'multi',()=>{multi=!multi;tools.close();if(multi&&tool!=='select')setTool('select');queue()},true);pressed(m,multi);
   }
   if(!id('rfPhoto').hidden&&!id('rfPhoto').offsetWidth)proxy(grid,id('rfPhoto'));
   const select=id('language').cloneNode(true);select.removeAttribute('id');select.value=id('language').value;
   select.setAttribute('aria-label',t(12));select.onchange=()=>{tools.close();id('language').value=select.value;id('language').dispatchEvent(new Event('change',{bubbles:true}))};grid.append(select)
  }
  const info=make('div',tools,'mt-info');if(!help)make('h3',info).textContent=t(7);
  if(mode==='page'){
   make('p',info).textContent=({
    ru:'Двумя пальцами увеличивай и перемещай лист. Одним пальцем перетаскивай элементы на незакреплённом листе.',
    en:'Use two fingers to zoom and pan the page. Drag elements with one finger on an unlocked page.',
    be:'Двума пальцамі змяняй маштаб і перамяшчай аркуш. Адным пальцам перацягвай элементы на незамацаваным аркушы.',
    kk:'Бетті екі саусақпен үлкейтіп, жылжыт. Құлпы ашық беттегі элементтерді бір саусақпен сүйре.',
    'zh-Hans':'双指缩放或平移页面。用单指在未锁定的页面上拖动元素。'
   })[html.lang]
  }else for(const i of mode==='guide'?[8]:[8,9,10])make('p',info).textContent=t(i);
  if(help)proxy(info,q('header [data-act=help]'));
  tools.showModal();tools.scrollTop=0
 }
 q('header [data-act=help]').addEventListener('click',e=>{
  if(e.isTrusted){e.stopPropagation();openTools(true)}
 });
 tools.onclick=e=>{if(e.target===tools){const r=tools.getBoundingClientRect();if(e.clientX<r.left||e.clientX>r.right||e.clientY<r.top||e.clientY>r.bottom)tools.close()}};
 const press=(code,shift=false)=>view.dispatchEvent(new KeyboardEvent('keydown',{code,key:code,bubbles:true,cancelable:true,shiftKey:shift}));
 const activate=()=>{if(drag?.ready&&ghostRoot.visible)placeDraft();queue()};
 function repaint(){
  raf=0;
  if(drag!==oldDraft){oldDraft=drag;precise=orbit=false;fine=false}
  if(mode!=='edit'||tool!=='select')multi=false;
  const drafting=!!drag,selected=!!selection.size;
  const sig=[html.lang,mode,tool,multi,precise,fine,orbit,selected,drag?.kind,drag?.ready,prefs.plane,!!beltDraft,!!route].join('/');
  if(sig===signature)return;signature=sig;
  guideMore.title=t(0);guideMore.setAttribute('aria-label',t(0));
  more.title=t(0);more.setAttribute('aria-label',t(0));shade.setAttribute('aria-label',t(2));
  more.classList.toggle('active',multi||tool==='wire'||tool==='link');
  strip.replaceChildren();strip.hidden=mode!=='edit'||(!drafting&&!selected&&!multi&&tool==='select'&&!beltDraft);
  tips.hidden=!drafting;tips.textContent=t(orbit?17:16);
  if(strip.hidden)return;
  if(!drafting)precise=false;
  const row=make('div',strip,'mt-row');
  button(row,drafting?t(4):t(2),'close',()=>{multi=false;id('menu').hidden=true;press('Escape');queue()}).id='mt-cancel';
  if(drafting){
   if(precise){
    const axes={XZ:'XZY',XY:'XYZ',YZ:'ZYX'}[prefs.plane]||'XZY';
    const keys=['ArrowLeft','ArrowRight','ArrowDown','ArrowUp','PageDown','PageUp'];
    if(prefs.plane==='XZ')keys.splice(2,2,'ArrowUp','ArrowDown');
    if(prefs.plane==='YZ')keys.splice(0,2,'ArrowRight','ArrowLeft');
    const nudges=make('div',strip,'mt-row');strip.prepend(nudges);
    keys.forEach((code,i)=>{const label=axes[i>>1]+(i%2?'+':'−');button(nudges,label,null,()=>press(code,fine))});
    pressed(button(row,t(18),null,()=>{fine=!fine;queue()}),fine)
   }else{
    ['KeyS','KeyA','KeyQ'].forEach((code,i)=>{
     const axis='XYZ'[i],b=button(row,t(11)+' '+axis,'rot',()=>press(code));b.append(axis);b.dataset.axis=axis
    })
   }
   if(drag.kind!=='pivot')pressed(button(row,t(5),'fine',()=>{precise=!precise;queue()}),precise);
   pressed(button(row,t(15),'orbit',()=>{orbit=!orbit;queue()}),orbit);
   const ok=button(row,t(drag.kind==='new'?3:14),'yes',activate);ok.id='mt-place';ok.className='solid';ok.disabled=!drag.ready
  }else if(beltDraft||tool==='wire'||tool==='link'){
   const src=toolbar.querySelector('[data-tool="'+tool+'"]');
   if(src&&!beltDraft)make('strong',row).textContent=src.textContent.trim();
   if(beltDraft||tool==='wire'&&route)button(row,t(14),'yes',()=>{press('Enter');queue()}).className='solid';
   else button(row,t(14),null,()=>{setTool('select');queue()}).className='solid'
  }else{
   pressed(button(row,t(6),'multi',()=>{multi=!multi;queue()}),multi);
   if(selected)for(const action of ['rotate','clone','hide','del'])proxy(row,toolbar.querySelector('[data-act="'+action+'"]'),true)
  }
 }
 function queue(){if(!raf)raf=requestAnimationFrame(repaint)}
 function centre(){
  const r=id('world').getBoundingClientRect();
  if(drag&&r.width&&r.height){drag.mouse=pointerInfo({clientX:r.left+r.width*.5,clientY:r.top+r.height*.46});showDraft()}
 }
 function preparePart(){model();id('query').blur();centre();queue()}
 doc.addEventListener('click',e=>{
  if(e.target.closest('[data-act=files]')){
   const trigger=q('#menu [data-act=examples]'),sub=id('rfExamples');
   if(trigger&&sub){
    for(const b of id('menu').querySelectorAll('button'))b.onpointerenter=null;
    const expand=trigger.onclick;
    trigger.onclick=event=>{
     event.stopPropagation();
     if(!sub.hidden){sub.hidden=true;trigger.setAttribute('aria-expanded','false');return}
     expand(event);trigger.scrollIntoView({block:'start'})
    }
   }
  }
  if(e.target.closest('#shelf .tile:not(:disabled),[data-act=clone],[data-act=paste]')&&drag)preparePart();
  if(e.target.closest('#sequence button,[data-mode]'))model();
  if(e.target.closest('[data-mode],[data-tool]'))multi=false;
  queue()
 });
 doc.addEventListener('keyup',queue);
 new MutationObserver(queue).observe(doc.body,{attributes:true,attributeFilter:['class']});
 new MutationObserver(queue).observe(html,{attributes:true,attributeFilter:['lang']});
 new MutationObserver(queue).observe(work,{attributes:true,attributeFilter:['data-tray']});
 // Loading a mesh can finish asynchronously, without a UI event.
 const load=loadDraft;loadDraft=function(d){load(d);queue()};
 const clear=clearDraft;clearDraft=function(){clear();queue()};
 const size=new ResizeObserver(()=>{
  if(drag&&!inside(drag.mouse))centre();
  if(mode==='page')paperUI();
  queue()
 });
 size.observe(id('world'));
 // A pending tap has no side effects until release. Two fingers always own
 // the rest of the gesture, even if one of them is lifted early.
 const fingers=new Map();
 let g=null,timer=0;
 const xy=e=>({clientX:e.clientX,clientY:e.clientY,pointerId:e.pointerId,button:0,buttons:1,shiftKey:multi&&!drag,preventDefault(){},stopImmediatePropagation(){}});
 const dist=(a,b)=>Math.hypot(a.clientX-b.clientX,a.clientY-b.clientY);
 function pair(){
  const [a,b]=fingers.values(),r=id('world').getBoundingClientRect();
  return {x:(a.clientX+b.clientX-r.width)/2-r.left,y:r.top+(r.height-a.clientY-b.clientY)/2,len:Math.max(8,dist(a,b))}
 }
 // Preserve an uncommitted part's pose while the camera moves. Reproject
 // the raw drag anchor so the next relative drag starts at the same point.
 function updateCamera(){
  const d=drag;
  if(!d?.ready||!d.grabAt||!d.shown){controls.update();return}
  const anchor=d.grabAt.clone().sub(d.offset);
  d.ready=false;
  try{controls.update()}finally{d.ready=true}
  const r=id('world').getBoundingClientRect(),at=projected(anchor,r);
  if(at){
   d.mouse=pointerInfo({clientX:r.left+at.x,clientY:r.top+at.y});
   if(d.release)d.release={x:d.mouse.clientX,y:d.mouse.clientY}
  }
  cueFor(null);
 }
 function turn(dx,dy){
  const v=camera.position.clone().sub(controls.target),radius=v.length();
  const k=3.8/Math.max(300,Math.min(view.clientWidth,view.clientHeight));
  const theta=Math.atan2(v.x,v.z)-dx*k,phi=clamp(Math.acos(clamp(v.y/radius,-1,1))-dy*k,.015,Math.PI-.015);
  camera.position.copy(controls.target).add(v.setFromSphericalCoords(radius,phi,theta));updateCamera()
 }
 function pinch(a,b){
  const v=camera.position.clone().sub(controls.target),d=v.length();
  const next=clamp(d*a.len/b.len,controls.minDistance,controls.maxDistance);
  const k=2*Math.tan(camera.fov*Math.PI/360)/Math.max(1,view.clientHeight);
  const shift=V([(a.x*d-b.x*next)*k,(a.y*d-b.y*next)*k,0]).applyQuaternion(camera.quaternion);
  controls.target.add(shift);camera.position.copy(controls.target).add(v.setLength(next));updateCamera()
 }
 function abort(){
  clearTimeout(timer);
  if(g?.kind==='move'&&held){held=null;cancelMove()}
  if(g?.kind==='bend'&&wireDrag)wireUp(g.start,true);
  g=null;queue()
 }
 function down(p){
  fingers.set(p.pointerId,p);surface.domElement.setPointerCapture(p.pointerId);
  clearTimeout(timer);id('menu').hidden=true;
  if(fingers.size>1){abort();g={kind:'camera',pair:pair()};return}
  view.focus({preventScroll:true});
  const a=mode==='edit'&&!drag&&!beltDraft&&!cableTool()&&tool!=='link'?hitObject(p):null;
  g={start:p,last:p,kind:'pending',a,draft:drag,mode,tool,
     handle:mode==='edit'&&!drag&&tool==='select'&&rodHandleAt(p),bend:cableTool()&&wireHit(p)?.type==='bend'};
  if(a)timer=setTimeout(()=>safe(()=>{
   if(!g||g.kind!=='pending'||drag||fingers.size!==1)return;
   g.kind='menu';partMenu(a,p,surface.domElement);queue()
  }),520)
 }
 function preview(p){
  const r=id('world').getBoundingClientRect();
  drag.mouse=pointerInfo({clientX:clamp(p.clientX,r.left+1,r.right-1),clientY:clamp(p.clientY,r.top+1,r.bottom-1)});
  showDraft()
 }
 function move(p){
  fingers.set(p.pointerId,p);
  if(!g)return;
  if(g.kind==='camera'){
   if(fingers.size===2){const next=pair();pinch(g.pair,next);g.pair=next}
   return
  }
  if(g.mode!==mode||g.tool!==tool||g.kind==='menu')return;
  const s=g.start;
  if(g.kind==='pending'){
   if(dist(s,p)<6)return;clearTimeout(timer);
   if(drag&&g.draft===drag&&!orbit){
    g.kind='preview';g.base=inside(drag.mouse)?drag.mouse:s
   }else if(g.bend){
    g.kind='bend';wireDown(s)
   }else if(!drag&&mode==='edit'&&!beltDraft&&(g.handle||g.a&&(tool==='move'||selection.has(g.a.u)))){
    g.kind='move';down3D(s)
   }else g.kind='turn'
  }
  if(g.kind==='turn')turn(p.clientX-g.last.clientX,p.clientY-g.last.clientY);
  if(g.kind==='move'||g.kind==='bend')motion3D(p);
  if(g.kind==='preview'&&drag===g.draft)preview({clientX:g.base.clientX+p.clientX-s.clientX,clientY:g.base.clientY+p.clientY-s.clientY});
  g.last=p;queue()
 }
 function tap(p){
  if(mode!=='edit'||drag!==g.draft)return;
  rememberPoint(p);
  if(drag){if(!orbit)preview(p);return}
  if(beltDraft)return beltPoint(p,true);
  if(cableTool()){
   if(g.bend){const h=wireHit(p);if(h?.type==='bend'){wireSelect(h.idx);wireRender()}return}
   return wireDown(p)
  }
  if(tool==='link'){const h=closestMark(p);return h?selectPort(h):cancelLink()}
  if(!multi&&tool==='select'&&wireRoot.children.length){
   const wire=pickWire(p,rayAt(p).intersectObjects(root.children,true)[0]);
   if(wire)return wireAction('edit/'+wire)
  }
  selectItem(g.handle?.a.u||g.a?.u,multi&&!!g.a)
 }
 function up(p,cancel){
  clearTimeout(timer);fingers.delete(p.pointerId);
  try{
   if(cancel){abort();return}
   if(!g)return;
   if(g.kind==='camera'){if(fingers.size>=2)g.pair=pair();return}
   if(g.mode!==mode||g.tool!==tool)return;
   if(g.kind==='pending'&&dist(g.start,p)<8)tap(p);
   if(g.kind==='move'||g.kind==='bend'){
    const r=id('world').getBoundingClientRect();
    p.clientX=clamp(p.clientX,r.left+1,r.right-1);p.clientY=clamp(p.clientY,r.top+1,r.bottom-1);
    up3D(p)
   }
  }finally{if(!fingers.size)g=null;queue()}
 }
 function pointer(e){
  if(e.pointerType!=='touch')return;
  const start=e.type==='pointerdown';
  if(start?e.target!==surface?.domElement:!fingers.has(e.pointerId)){
   if(e.type==='pointermove'&&drag?.kind==='new'&&e.target!==surface?.domElement)e.stopPropagation();
   return
  }
  e.stopImmediatePropagation();if(e.cancelable)e.preventDefault();
  const p=xy(e);
  safe(()=>{if(start)down(p);else if(e.type==='pointermove')move(p);else up(p,e.type!=='pointerup')})
 }
 for(const type of ['pointerdown','pointermove','pointerup','pointercancel','lostpointercapture'])window.addEventListener(type,pointer,{capture:true,passive:false});
 function reset(){abort();fingers.clear()}
 window.addEventListener('blur',reset);
 window.addEventListener('resize',reset);
 // A second finger on a sheet cancels a temporary layer drag. Zoom
 // the page in place without re-rendering every model on each move.
 const paper=id('paper'),points=new Map();
 let zooming=false,pan=false;
 function paperPointer(e){
  if(e.pointerType!=='touch')return;
  const n=e.pointerId,down=e.type==='pointerdown';
  if(down){
   if(mode!=='page'||!paper.contains(e.target))return;
   points.set(n,xy(e));
   if(points.size===1){
    pan=paperPreview||paperLocked()||!e.target.closest('[data-layer]');
    if(pan)paper.setPointerCapture(n);
    return
   }
   zooming=true;
   if(layoutDrag||paperOrbit)finishLayoutDrag(null,true);
   for(const key of points.keys())if(!paper.hasPointerCapture(key))paper.setPointerCapture(key)
  }
  if(!points.has(n))return;
  if(e.type==='lostpointercapture'&&e.target!==paper&&zooming)return;
  if(zooming||pan&&e.type==='pointermove'){
   e.stopImmediatePropagation();if(e.cancelable)e.preventDefault()
  }
  if(e.type==='pointermove'){
   const prev=points.get(n),other=Array.from(points.values()).find(pt=>pt.pointerId!==n);
   points.set(n,xy(e));
   if(zooming&&points.size===2&&other){
    const sheet=paper.querySelector('.pWrap');if(!sheet)return;
    const rect=sheet.getBoundingClientRect(),old=pageZoom;
    const startX=(prev.clientX+other.clientX)/2,startY=(prev.clientY+other.clientY)/2;
    pageZoom=clamp(old*dist(e,other)/Math.max(1,dist(prev,other)),30,300);
    sheet.style.width=rect.width*pageZoom/old+'px';
    const now=sheet.getBoundingClientRect();
    paper.scrollLeft+=now.left+(startX-rect.left)*pageZoom/old-(e.clientX+other.clientX)/2;
    paper.scrollTop+=now.top+(startY-rect.top)*pageZoom/old-(e.clientY+other.clientY)/2;
    q('#paperTools [data-act="print:zoom"]').textContent=Math.round(pageZoom)+'%'
   }else if(pan&&!zooming){
    paper.scrollLeft+=prev.clientX-e.clientX;paper.scrollTop+=prev.clientY-e.clientY
   }
  }else if(!down){
   points.delete(n);
   if(!points.size){if(zooming)pageZoom=Math.round(pageZoom);zooming=pan=false}
  }
 }
 for(const type of ['pointerdown','pointermove','pointerup','pointercancel','lostpointercapture'])window.addEventListener(type,paperPointer,{capture:true,passive:false});
 window.addEventListener('blur',()=>{points.clear();zooming=pan=false});
 // Keep search results reachable when the phone's virtual keyboard opens.
 function keyboard(){
  const v=window.visualViewport;
  const h=v&&v.scale===1&&doc.activeElement?.matches('input,textarea')&&innerHeight-v.height>90;
  if(h)html.style.setProperty('--mt-h',Math.round(v.height)+'px');else html.style.removeProperty('--mt-h');
  html.classList.toggle('mt-keyboard',!!h)
 }
 window.visualViewport?.addEventListener('resize',keyboard);doc.addEventListener('focusin',keyboard);doc.addEventListener('focusout',()=>requestAnimationFrame(keyboard));
 html.classList.add('mt');queue();
})();
