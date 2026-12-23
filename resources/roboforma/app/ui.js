'use strict';
const icons={air:'M4 3h6v4H4zM5 7v7a6 6 0 0 0 12 0v-3h-4v3a2 2 0 0 1-4 0V7M12 7h6v4h-6z',wire:'M2 8V4h5v4H2m2.5 0v7a4 4 0 0 0 8 0V9a3.5 3.5 0 0 1 7 0v7M17 16h5v4h-5z',
 down:'M6 9l6 6 6-6',left:'M15 5l-7 7 7 7',right:'M9 5l7 7-7 7',up:'M6 15l6-6 6 6',plus:'M12 5v14M5 12h14',minus:'M5 12h14',out:'M12 16V3m-5 5 5-5 5 5M4 13v7h16v-7',save:'M4 3h13l4 4v14H4zM8 3v6h8V3M8 21v-8h9v8',folder:'M3 19V5h6l2 3h9v3M3 19l3-8h16l-3 8z',undo:'M4 10h10a6 6 0 0 1 0 12h-2M4 10l5-5M4 10l5 5',redo:'M20 10H10a6 6 0 0 0 0 12h2M20 10l-5-5m5 5-5 5',cursor:'M4 3l15 10-7 1-3 7z',move:'M12 2v20M2 12h20M8 6l4-4 4 4M8 18l4 4 4-4M6 8l-4 4 4 4m12-8 4 4-4 4',rotate:'M3 11a9 9 0 1 1 3 8M3 4v7h7',copy:'M8 8h13v13H8zM4 16H3V3h13v1',trash:'M3 6h18M9 6V3h6v3m-9 0 1 15h10l1-15M10 10v7m4-7v7',eye:'M2 12Q12-4 22 12 12 28 2 12M9 12a3 3 0 1 0 6 0 3 3 0 1 0-6 0',grid:'M3 3h18v18H3zM9 3v18m6-18v18M3 9h18M3 15h18',star:'M12 2l3 6 7 1-5 5 1 7-6-3-6 3 1-7-5-5 7-1z',plusbox:'M4 3h16v18H4zM12 8v8m-4-4h8',check:'M12 2l9 4v5q0 7-9 11Q3 18 3 11V6zM8 12l3 3 5-6',link:'M9 14l6-6m-5 0 4-4a4.25 4.25 0 0 1 6 6l-4 4m-2 2-4 4a4.25 4.25 0 0 1-6-6l4-4',magnet:'M4 4h5v9a3 3 0 0 0 6 0V4h5v9a8 8 0 0 1-16 0zM4 9h5m6 0h5',target:'M3 12a9 9 0 1 1 18 0 9 9 0 1 1-18 0M9 12a3 3 0 1 0 6 0 3 3 0 1 0-6 0M12 1v4m0 14v4M1 12h4m14 0h4',chip:'M5 5h14v14H5zM9 9h6v6H9zM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3M19 9h3m-3 6h3',camera:'M2 7h5l2-3h6l2 3h5v13H2zM8 13a4 4 0 1 0 8 0 4 4 0 1 0-8 0',fit:'M3 9V3h6m6 0h6v6m0 6v6h-6m-6 0H3v-6',home:'M2 11l10-9 10 9M5 9v12h14V9M10 21v-7h4v7',cube:'M12 2l10 5v10l-10 5-10-5V7zM2 7l10 5 10-5m-10 5v10',search:'M3 10a7 7 0 1 1 14 0 7 7 0 1 1-14 0M15 15l6 6',help:'M2 12a10 10 0 1 1 20 0 10 10 0 1 1-20 0M9 9a3 3 0 1 1 4 3q-1 0-1 2m0 3v.1',settings:'M3 6h5m4 0h9M3 12h10m4 0h4M3 18h3m4 0h11M8 4h4v4H8zM13 10h4v4h-4zM6 16h4v4H6z',play:'M6 3l14 9-14 9z',sun:'M6 12a6 6 0 1 0 12 0 6 6 0 1 0-12 0M12 1v2m0 18v2M1 12h2m18 0h2M4 4l2 2m12 12 2 2m0-16-2 2M4 20l2-2',print:'M6 9V3h12v6M6 18H3V9h18v9h-3M6 14h12v7H6z',close:'M5 5l14 14m0-14L5 19',edit:'M3 21l5-1L21 7l-4-4L4 16zM13 7l4 4',more:'M5 12h.2m6.8 0h.2m6.8 0h.2'};
const ic=k=>'<svg class="ic" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="'+(k==='more'?4:1.75)+'" stroke-linecap="round" stroke-linejoin="round"><path d="'+(icons[k]||icons.cube)+'"/></svg>';
document.querySelectorAll('[data-icon]').forEach(x=>x.innerHTML=ic(x.dataset.icon));
const esc=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'})[c]),btn=(a,t,cl='',tip='')=>'<button type="button" class="'+cl+'" data-act="'+esc(a)+'" title="'+esc(tip)+'">'+t+'</button>',ib=(a,icon,tip)=>btn(a,ic(icon),'mini',tip),opts=(rows,val)=>rows.map(([k,t])=>'<option value="'+esc(k)+'" '+(String(k)===String(val)?'selected':'')+'>'+esc(t)+'</option>').join('');
let backStack=[],forwardStack=[],folded=new Set(),favoritesOnly=false,playing=null,toastTimer,modalAction=null,shelfKey='',observer,job=0,stamp=0,copyBin=[],pivotMode=false,replaceMode=false;
function notify(msg,ms=3500){$('toast').textContent=msg;clearTimeout(toastTimer);toastTimer=setTimeout(()=>$('toast').textContent='',ms)}
function fail(e){
 console.error(e);let msg=e instanceof SyntaxError?rfT('app.invalidFile'):e instanceof TypeError||e instanceof RangeError||e.name==='NotReadableError'?rfT('app.fileError'):e.message||String(e);notify(msg,5500);
 if($('dialog').open){let host=$('modal'),warn=document.createElement('p');warn.className='warn';warn.textContent=msg;host.querySelector('.issue')?.remove();warn.classList.add('issue');host.appendChild(warn)}
}
function safe(f){try{let x=f();if(x?.catch)x.catch(fail)}catch(e){fail(e)}}
function modal(title,body,ok='',onYes=null,wide=false){
 if(study)endStudy();
 $('menu').hidden=true;modalAction=onYes;$('dialog').style.width=wide?'min(750px,92vw)':'';
 $('modal').innerHTML='<div class="row"><h2>'+esc(title)+'</h2>'+ib('cancel','close',rfT("ui.4ae50d307"))+'</div><div class="modalbody">'+body+'</div><div class="modalfoot">'+btn('cancel',ok?rfT("ui.0ec753be8"):rfT("ui.4ae50d307"),'flat')+(ok?btn('yes',esc(ok),'solid'):'')+'</div>';
 if(!$('dialog').open)$('dialog').showModal()
}
function ask(label,text,existing,fn){modal(label,'<label>'+esc(text)+'<input id="answer" maxlength="105" value="'+esc(existing)+'"></label>',rfT("ui.768af6776"),()=>fn($('answer').value.trim()));$('answer').select()}
let subMenuRect=null;
function menu(el,rows,mouse=null){
 const r=el===subMenuRect?.el?subMenuRect.rect:el.getBoundingClientRect();subMenuRect=null;
 $('menu').innerHTML=rows.map(r=>!r?'<hr>':btn(r[0],esc(r[1]))).join('');$('menu').hidden=false;
 const panel=$('menu'),gap=6;
 if(panel.querySelector('[data-act=examples]'))examplesMenu(panel);
 // Measure without stale coordinates. Anchor header menus below their button.
 panel.style.left=panel.style.top='0px';panel.scrollTop=0;
 const header=!mouse&&el.closest?.('header'),y=mouse?.clientY??r.bottom+4;
 panel.style.maxHeight=Math.max(60,innerHeight-(header?y:gap)-gap)+'px';
 panel.style.left=clamp(mouse?.clientX??r.left,gap,Math.max(gap,innerWidth-panel.offsetWidth-gap))+'px';
 panel.style.top=clamp(y,gap,Math.max(gap,innerHeight-panel.offsetHeight-gap))+'px'
}
function examplesMenu(panel){
 const trigger=panel.querySelector('[data-act=examples]'),sub=document.createElement('div');
 const rows=[['sample:ev3',rfT("ui.8bc5655ae")],['sample:wires',rfT("ui.c6404c470")],['sample:gears',rfT("ui.ee25188ed")],['sample:vex',rfT("ui.7d53f249d")],['sample:belt',rfT('render.beltExample')],['sample:iq2',rfT("ui.e3bd8afbf")],['sample:twin',rfT("ui.b5aec1877")],['sample:E7',rfT("ui.43586e803")],...[1,2,3,4].map(n=>['sample:CameraE7 '+n,(rfT("ui.b6c2fe609")+" ")+n])];
 sub.id='rfExamples';sub.hidden=true;sub.setAttribute('aria-label',rfT('render.examples'));
 trigger.setAttribute('aria-controls',sub.id);trigger.setAttribute('aria-expanded','false');
 trigger.insertAdjacentHTML('beforeend',ic('right'));
 function close(){sub.hidden=true;trigger.setAttribute('aria-expanded','false')}
 function show(){
  if(!sub.hidden)return;
  if(!sub.childElementCount)sub.innerHTML=rows.map(([a,n])=>btn(a,esc(n.slice(n.indexOf('·')+1).trim()))).join('');
  sub.hidden=false;trigger.setAttribute('aria-expanded','true');
  const r=trigger.getBoundingClientRect(),width=sub.offsetWidth;
  sub.style.left=clamp(r.right+width+6<innerWidth?r.right-1:r.left-width+1,6,Math.max(6,innerWidth-width-6))+'px';
  sub.style.top=clamp(r.top-6,6,Math.max(6,innerHeight-sub.offsetHeight-6))+'px'
 }
 for(const b of panel.querySelectorAll('button'))b.onpointerenter=()=>b===trigger?show():close();
 trigger.onclick=e=>{e.stopPropagation();show();sub.firstElementChild.focus({preventScroll:true})};
 trigger.onkeydown=e=>{if(e.key==='ArrowRight'){e.preventDefault();trigger.click()}};
 sub.onkeydown=e=>{
  const k=e.key;
  if(!['ArrowDown','ArrowUp','ArrowLeft','Escape'].includes(k))return;
  e.stopPropagation();e.preventDefault();
  if(k==='ArrowLeft'||k==='Escape'){close();trigger.focus();return}
  (k==='ArrowDown'?e.target.nextElementSibling||sub.firstElementChild:e.target.previousElementSibling||sub.lastElementChild).focus()
 };
 panel.append(sub)
}
function remember(){try{localStorage.setItem('rf-prefs',JSON.stringify(prefs))}catch{}}
function persist(){if(window.RoboMostNative?.embedded){window.formaChanged?.();return}if(!project.items.length)return;try{localStorage.setItem('rf-current',projectFile(project))}catch{notify(rfT("ui.c113e1646"))}}
function commit(before,rebuild=false){
 if(project.steps.some(t=>t.nodeId))syncNodes();
 if(project.items.length>2000||project.steps.length>1000){project=JSON.parse(before);refresh();throw Error(rfT("ui.7e185b563"))}
 const lost=syncBelts(project);
 if(lost.length)notify(beltText('lost'));
 else for(const a of project.items)if(a.belt&&beltCache.get(a)?.error){notify(beltText(beltCache.get(a).error));break}
 if(rebuild)rebuildLinks(project);
 cleanRoutes(project);
 if(project.steps.some(t=>t.manual)){
  const old=JSON.parse(before),by=new Map(old.items.map(a=>[a.u,a])),changed=new Set();
  for(let a of project.items){let b=by.get(a.u);if(!b||a.id!==b.id||a.s!==b.s||a.c!==b.c||a.p.join()!==b.p.join()||a.q.join()!==b.q.join()||a.spin!==b.spin||a.spinB!==b.spinB){changed.add(a.s);if(b)changed.add(b.s)}by.delete(a.u)}
  for(let a of by.values())changed.add(a.s);
  for(let j of changed)if(project.steps[j]?.manual)project.steps[j].review=true
 }
 if(before===JSON.stringify(project)){refresh();return}
 backStack.push(before);if(backStack.length>60)backStack.shift();forwardStack=[];dirty=true;persist();refresh()
}
function change(fn,rebuild=false){
 if(beltDraft)endBelt();
 if(drag||held)cancelMove();
 const before=JSON.stringify(project);
 try{fn();commit(before,rebuild)}catch(e){project=JSON.parse(before);refresh();throw e}
}
function undo(redo=false){
 if(beltDraft)return beltAction("cancel");
 if(drag||held)return cancelMove();
 const src=redo?forwardStack:backStack,dest=redo?backStack:forwardStack;
 if(!src.length)return;
 resetWire();
 dest.push(JSON.stringify(project));project=JSON.parse(src.pop());stepIdx=clamp(stepIdx,0,project.steps.length-1);selection.clear();pendingPort=null;dirty=true;persist();refresh()
}
function startDirection(m){
 if(m.items.some(a=>a.belt)&&m.items[0]?.id==='VX-228-2500-042')return V([.45,.64,1.52]);
 const gear=m.items.find(a=>a.id==='3649');
 if(gear&&m.items.some(a=>a.id==='10928'))return port(gear,0).n.add(V([0,.25,-.16]));
 return m.items[0]?.id==='95658'?V([-.9,.85,-1.35]):null
}
function replaceProject(m,changeFlag=false){
 window.formaReplaced?.();
 resetWire();cancelMove();editNode="";closedNodes.clear();detailExpanded=paletteExpanded=false;resetRows();stopPlay();replaceMode=false;project=m;stepIdx=m.steps.length-1;selection.clear();folded.clear();mode='edit';tool='select';dirty=changeFlag;backStack=[];forwardStack=[];pendingPort=null;job++;$('query').value='';$('category').value='';favoritesOnly=false;persist();refresh();resizeView();frame(visible(),true,startDirection(m))
}
function safeguard(fn){if(!dirty)return fn();modal(rfT("ui.2ad6a9f40"),rfT("ui.8be2c66d9")+btn('savefirst',rfT("ui.2a27ca9f4"),'flat'),rfT("ui.3f75368ab"),fn)}
async function openModel(m,flag=false){
 let ticket=++job;notify(rfT("ui.b2317d6a5"),16000);
 await prepare([...m.items,...cableRows(m),...(m.wires?.length?[{id:'55804'}]:[])]);if(ticket!==job)return;
 replaceProject(m,flag);notify(fieldText(m,'title')+' · '+RFText.count('count.parts',m.items.length))
}
function selectItem(u,extra=false){
 if(beltDraft)endBelt();
 if(drag)cancelMove();
 if(!extra)selection.clear();let a=byUid(u);
 if(a){
 if(editNode&&!inWorkspace(a))editNode='';
 let group=nodeGroup(a),remove=extra&&selection.has(u);
 for(let n of group)remove?selection.delete(n.u):selection.add(n.u);
 if(!remove){selection.delete(u);selection.add(u)}stepIdx=editNode?a.s:nodePlan(project).at[a.s]?.mount??a.s}
 pendingPort=null;sceneParts();inspector();chromeUI()
}
function setTool(t){cancelMove();resetWire();tool=t;pendingPort=null;if(t==='wire'||t==='air')selection.clear();sceneParts();chromeUI();inspector()}
function cancelLink(){pendingPort=null;drawPorts();chromeUI()}
function selectPort(h){
 if(!pendingPort){
  selectItem(h.a.u,false);pendingPort={u:h.a.u,i:h.i,variants:h.variants};drawPorts();chromeUI();return
 }
 let a=byUid(pendingPort.u),b=h.a;if(!a||selection.has(b.u))return cancelLink();
 let pair;
 for(let i of pendingPort.variants)for(let j of h.variants)if(!pair&&can(port(a,i).t,port(b,j).t))pair=[i,j];
 if(!pair)return notify(rfT("ui.d9648c482"));
 const [i,j]=pair;
 if(project.links.some(l=>(l.a===b.u&&l.i===j||l.b===b.u&&l.j===j)&&!selection.has(l.a)&&!selection.has(l.b)))return notify(rfT("ui.b33913b6e"));
 pendingPort=null;tool='select';change(()=>mate(project,allSelected(),a,i,b,j));notify((rfT("ui.2250a83bd")+" ")+a.id+(" "+rfT("ui.a59e2c242")+" ")+b.id)
}
function updateColors(){
 document.body.className=[mode,prefs.light?'light':'',prefs.blue?'blue':''].join(' ');
 if(prefs.blue)document.querySelector('.brand img').style.filter='hue-rotate(119deg)';else document.querySelector('.brand img').style.filter=''
}
// Only the desktop launcher supplies this one-shot fragment. A normal file,
// an embedded page and a regular browser tab keep their usual title and size.
let launchTitle='';
function desktopLaunch(){
 const match=/^#rf-window=([a-f0-9]{16})$/.exec(window.location?.hash||'');
 if(!match||window.location.protocol!=='file:'||window.top!==window)return;
 try{history.replaceState(null,'',location.href.split('#')[0])}catch{}
 launchTitle='RoboForma ['+match[1]+']';document.title=launchTitle;
 const started=performance.now(),timer=setInterval(()=>{
  const elapsed=performance.now()-started;
  const large=window.outerWidth>=screen.availWidth-4&&window.outerHeight>=screen.availHeight-4;
  if(elapsed<1200&&(!large||elapsed<180))return;
  clearInterval(timer);launchTitle='';
  document.title=project?fieldText(project,'title')+' — RoboForma 0.1.4':'RoboForma 0.1.4'
 },60)
}
function chromeUI(){
 updateColors();if(selection.size!==1)replaceMode=false;
 $('swapMode').disabled=selection.size!==1;$('swapMode').classList.toggle('active',replaceMode);$('insertMode').classList.toggle('active',!replaceMode);
 $('title').textContent=fieldText(project,'title');$('saved').textContent=dirty?'•':'';document.title=launchTitle||fieldText(project,'title')+' — RoboForma 0.1.4';
 document.querySelectorAll('[data-mode]').forEach(b=>b.classList.toggle('active',b.dataset.mode===mode));
 document.querySelectorAll('[data-tool]').forEach(b=>b.classList.toggle('active',b.dataset.tool===tool));
 document.querySelectorAll('[data-flag]').forEach(b=>b.classList.toggle('active',!!prefs[b.dataset.flag]));
 const lock=(a,v)=>document.querySelectorAll('button[data-act="'+a+'"]').forEach(b=>b.disabled=!!v);
 lock('undo',!backStack.length);lock('redo',!forwardStack.length);
 for(let a of ['hide','clone','del'])lock(a,!selection.size);lock('rotate',!selection.size&&!drag);
 lock('back',stepIdx<=0);lock('forward',stepIdx===project.steps.length-1);
 $('progress').textContent=rfT('ui.stepRange',stepIdx+1,project.steps.length);

}
function observeTile(node){
 if(!observer)observer=new IntersectionObserver(events=>{for(let ev of events)if(ev.isIntersecting){
  let pic=ev.target;observer.unobserve(pic);safe(()=>thumb(pic,pic.dataset.id,pic.dataset.c))
 }},{rootMargin:'160px'});
 observer.observe(node)
}
const shelfOrder=['Электроника','Балки и рамы','Оси и втулки','Штифты','Соединители','Передачи','Колёса','Тяги и шарниры','Кирпичики и пластины','Панели','Минифигурки','Разное'];
const foldedShelf=new Set();
function foldShelfSection(el){
 const section=el.closest('.shelfSection'),key=section.dataset.foldKey;
 const close=el.getAttribute('aria-expanded')==='true';
 if(close)foldedShelf.add(key);else foldedShelf.delete(key);
 const entry=section.querySelector('.shelfList');
 entry.hidden=close;el.setAttribute('aria-expanded',String(!close));
 if(close&&section.getBoundingClientRect().top<$('shelf').getBoundingClientRect().top)
  section.scrollIntoView({block:'start'})
}
// Compare physical lengths before names. Variants of one catalogue entry
// are expanded into colours only after ordering, without touching kit rows.
function compareParts(a,b){
 return (a.shelfRank??1e6)-(b.shelfRank??1e6)||a.id.localeCompare(b.id)
}
function shelf(force=false){
 const b=project.brand,k=project.kit,bag=stock(project),rows=kitRows(project),chosen=primary()?.id;
 const foldName=x=>x.toLowerCase().replace(/(\d)м/g,'$1m').replace(/[xх×]/g,'×').replace(/ё/g,'е');
 const term=foldName($('query').value.trim()),cat=$('category').value,host=$('shelf');
 const key=[b,k,chosen,term,cat,favoritesOnly,JSON.stringify(project.counts),...prefs.favorites,...counts(project).map(d=>d.id+d.c+'.'+d.n)].join('|');
 if(!force&&key===shelfKey)return;shelfKey=key;
 const scroll=host.scrollTop;
 const picked=kitSelection(project),free=unlimitedBrands(picked);
 $('kit').textContent=!picked.size?rfT('rm2.all'):picked.size===1?(groupKits.has(k)?kitGroupTitle(k):RFText.kit(k,RF.kits[k].name)+(picked.get(k)>1?' ×'+picked.get(k):'')):rfT('rm2.kits')+' · '+picked.size;
 const variants=new Map();
 for(const row of rows||[]){if(!variants.has(row[0]))variants.set(row[0],[]);variants.get(row[0]).push(row)}
 const available=RF.list.filter(d=>!isCable(d.id)&&!flatHoses.has(d.id)&&(!picked.size||variants.has(d.id)||free.has(d.b))).sort(compareParts);
 const rank=x=>shelfOrder.includes(x)?shelfOrder.indexOf(x):shelfOrder.length;
 const visual=d=>zmType(d)||d.cat;
 const baseCats=[...new Set(available.map(t=>t.cat))].sort((a,b)=>rank(a)-rank(b)||a.localeCompare(b,'ru'));
 const zcats=zmGroups.filter(n=>available.some(d=>zmType(d)===n));
 const cats=baseCats.flatMap(n=>n==='Электроника'?[n,...zcats]:[n]);
 const filter=cats.includes(cat)?cat:'';
 const caption=n=>(zcats.includes(n)&&b==='*'?'ZMROBO · ':'')+RFText.label(n);
 $('category').innerHTML=opts([['',rfT("ui.b3bf7ed4b")],...cats.map(k=>[k,(zcats.includes(k)?'　':'')+caption(k)])],filter);
 const grouped=new Map(cats.map(c=>[c,[]]));
 let n=0,html='';
 for(const d of available){
  if(filter&&d.cat!==filter&&visual(d)!==filter||favoritesOnly&&!prefs.favorites.includes(d.id)||term&&!foldName(d.name+' '+(RFStrings['part.'+d.id]||[]).join(' ')+' '+caption(d.cat)+' '+caption(visual(d))+' '+d.id+' '+d.alt+' '+d.cat+' '+visual(d)+' '+(d.tags||'')).includes(term))continue;
  for(const [,c] of (variants.get(d.id)||[[d.id,d.default]])){
   const rec=bag.get(d.id+'|'+c),hex=paint(d,c),label=d.name+' · '+d.id+' · '+paintLabel(d,c);
   grouped.get(visual(d)).push('<button draggable="true" class="tile '+(rec&&rec.rest<=0?'out ':'')+(chosen===d.id?'picked':'')+'" data-key="'+d.id+'" data-color="'+esc(c)+'" data-fav="'+prefs.favorites.includes(d.id)+'" title="'+esc(label)+'"><img draggable="false" alt="" data-id="'+d.id+'" data-c="'+esc(c)+'">'+(hex?'<span class="dot" style="--chip:#'+hex+'"></span>':'')+(rec?'<b>×'+rec.rest+'</b>':'')+'<small>'+esc(d.short||d.name)+'</small></button>');n++
  }
 }
 for(const [index,name] of cats.entries()){
  const items=grouped.get(name);if(!items.length)continue;
  if(filter&&!(filter==='Электроника'&&zcats.length)){html=items.join('');break}
  const groupKey=[b,k,term,favoritesOnly,name].join('|'),fold=foldedShelf.has(groupKey);
  html+='<section class="shelfSection" data-fold-key="'+esc(groupKey)+'">'+
   '<button class="shelfHeading" data-act="foldShelf" aria-expanded="'+!fold+'" aria-controls="bin'+index+'">'+ic('down')+'<span>'+esc(caption(name))+'</span><small>'+items.length+'</small></button>'+
   '<div class="shelfList" id="bin'+index+'"'+(fold?' hidden':'')+'>'+items.join('')+'</div></section>'
 }
 $('count').textContent=RFText.count('count.entries',n);host.innerHTML=html||("<div style=\"grid-column:1/-1\" class=\"muted\">"+rfT("ui.d810b1117")+"</div>");
 document.querySelector('[data-act="fav"]').classList.toggle('active',favoritesOnly);
 host.scrollTop=force?0:scroll;
 observer?.disconnect();host.querySelectorAll('img').forEach(observeTile)
}

function allowedStock(m){
 if(!m.strict||!m.kit)return;
 if([...stock(m).values()].some(d=>d.rest<0))throw Error(rfT("ui.b744589a5"))
}
function removeSelected(){
 if(!selection.size)return;change(()=>{project.items=project.items.filter(a=>!selection.has(a.u));project.links=project.links.filter(l=>!selection.has(l.a)&&!selection.has(l.b));selection.clear();pendingPort=null})
}
function duplicate(list=allSelected(),copies=list===copyBin?copyPlan:nodeCopies(list)){
 if(!list.length||mode!=='edit')return;
 cancelMove();const batch=clone(list),gs=new Map();
 for(const a of batch){a.u=uid();a.s=project.steps.length-1;a.hide=false;if(a.g){if(!gs.has(a.g))gs.set(a.g,uid());a.g=gs.get(a.g)}}
 const refs=new Map(list.map((a,i)=>[a.u,batch[i].u]));
 for(const a of batch)if(a.belt){
  if(a.belt.every(u=>refs.has(u)))a.belt=a.belt.map(u=>refs.get(u));else delete a.belt
 }
 syncBelts({items:batch});
 allowedStock({...project,items:[...project.items,...batch]});
 const rect=surface.domElement.getBoundingClientRect();
 const mouse=lastCanvasPoint&&inside(lastCanvasPoint,rect)?{...lastCanvasPoint,shiftKey:false}:{clientX:rect.left+rect.width/2,clientY:rect.top+rect.height/2};
 const d=startDraft('new',batch,V(),mouse,prefs.plane);d.copy=true;
 if(copies?.leads?.length){
  const uids=new Map(list.map((a,j)=>[a.u,batch[j].u]));
  d.leads=copies.leads.map(w=>({
   ...clone(w),u:uid(),from:{...w.from,u:uids.get(w.from.u)},to:{...w.to,u:uids.get(w.to.u)},
   via:w.via.map(p=>({...p,u:uids.get(p.u)}))
  }))
 }
 if(copies?.length&&!editNode)d.nodeCopy=copies.map(o=>{
  const steps=clone(o.steps);
  for(const t of steps)if(t.pull)for(const v of t.pull)v.u=batch[list.findIndex(a=>a.u===v.u)]?.u;
  return {...o,steps,items:o.items.map(([i,j])=>[batch[i].u,j])}
 });
 const tmp={items:batch,links:[]};rebuildLinks(tmp);d.occupied=occupiedPorts(tmp,d.ids);
 loadDraft(d);chromeUI()
}
let drivePick='',drivePreview=null;
function sliderMarkup(a){
 const axes=driveAxes(project,a);if(!axes.length)return '';
 let current=axes.find(x=>a.u+'/'+x.i===drivePick)||axes[0];
 const d=meta(a.id),teeth=d.gear?d.teeth:0;
 const which=axes.length<2?'':("<select id=\"bearingPick\" aria-label=\""+rfT("ui.589e9b1fc")+"\" data-change=\"bearing\">")+opts(axes.map(x=>[x.i,(x.name||(x.dist<.1?rfT("ui.05b1c112d"):pointName(x.t)+' №'+(x.i+1)))+(x.used?(" "+rfT("ui.112ebdbdf")):'')]),current.i)+'</select>';
 const plan=drivePlan(project,a,current.i),title=motorDrive.has(a.id)?rfT("ui.bcc158f6e"):rfT("ui.5158c9f9c");
 const hint=plan.error||rfT("ui.a43db4cf7");
 const range=teeth?clamp(Math.round(3600/teeth)/10,5,45):180;
 const label=plan.rows?.length>1?' · '+RFText.count('count.parts',plan.rows.length):'';
 return '<div class="shaft" data-axis="'+current.i+'" title="'+esc(hint)+'"><div class="shaftTitle"><b>'+title+label+'</b>'+
  (teeth?btn('shaft:'+180/teeth,rfT("ui.14dbb95ec"),'flat mini',(rfT("ui.a67b29080")+" ")+round(180/teeth,3)+'°'):'')+'</div>'+which+
  (plan.error?'<small>'+esc(plan.error)+'</small>':
  '<div class="shaftTurn">'+btn('shaft:-0.5','−','flat',rfT("ui.cbffa5d01"))+
  '<input type="range" min="-'+range+'" max="'+range+("\" step=\"0.1\" value=\"0\" aria-label=\""+rfT("ui.270f30f6d")+"\" data-change=\"shaft\" id=\"shaftRange\">")+
  btn('shaft:0.5','+','flat',rfT("ui.7f8575e93"))+("<input type=\"number\" min=\"-360\" max=\"360\" step=\"any\" aria-label=\""+rfT("ui.6440763b6")+"\" data-change=\"shaft\" value=\"0\" id=\"shaftValue\">°</div>"))+'</div>'
}
function currentDrive(){
 const a=primary();if(!a||mode!=='edit'||drag||held)return null;
 return drivePlan(project,a,Number(drivePick.split('/')[0]===a.u?drivePick.split('/')[1]:NaN))
}
function commitDrive(degrees){
 const plan=currentDrive();drivePreview=null;
 if(!plan)return;
 if(plan.error)return notify(plan.error);
 if(!degrees||!Number.isFinite(degrees)){sceneParts();return inspector()}
 change(()=>applyDrive(plan,clamp(degrees,-360,360)),true)
}
function previewDrive(el){
 const plan=drivePreview?.plan||currentDrive();if(!plan||plan.error)return;
 const deg=clamp(Number(el.value)||0,-360,360);
 drivePreview={el,plan};
 const other=$(el.id==='shaftRange'?'shaftValue':'shaftRange');if(other)other.value=deg;
 for(const next of drivePoses(plan,deg)){
  const obj=objMap.get(next.u);if(!obj)continue;
  obj.position.copy(V(next.p));obj.quaternion.copy(Q(next.q));moveRotor(obj,next);obj.updateMatrixWorld(true)
 }
 for(const o of effects.children)if(o.isBoxHelper||o.type==='BoxHelper')o.update();
 schedule()
}
function cancelDrive(){
 if(!drivePreview)return;
 const {el}=drivePreview;drivePreview=null;el.value=0;sceneParts();inspector()
}
$('right').addEventListener('input',e=>{if(e.target.dataset.change==='shaft')safe(()=>previewDrive(e.target))});
$('right').addEventListener('pointercancel',cancelDrive);
document.addEventListener('keydown',e=>{
 if(e.code==='Escape'&&drivePreview){e.preventDefault();e.stopImmediatePropagation();cancelDrive()}
 if(e.code==='Enter'&&e.target.id==='shaftValue'){e.preventDefault();e.stopImmediatePropagation();e.target.blur()}
},true);


function rotatePicked(axis=prefs.axis,angle=prefs.angle,hinge=false){
 const a=primary();if(!a)return;
 const info=ballInfo(a);if(info){
  const n=clone(a);if(!rotateRodKey(n,info,info.both?'KeyQ':'KeyA',angle))return notify(rfT("ui.badcefcfb"));
  return change(()=>{a.p=n.p;a.q=n.q},true)
 }
 let v=V();v.setComponent('XYZ'.indexOf(axis),1);
 let pivot=selection.size===1?V(a.p):bounds(allSelected()).getCenter(V());
 if(hinge){
  const l=project.links.find(l=>selection.has(l.a)!==selection.has(l.b));if(!l)return notify(rfT("ui.b574a930e"));
  let u=selection.has(l.a)?l.a:l.b,x=port(byUid(u),u===l.a?l.i:l.j);v=x.n;pivot=x.p
 }
 change(()=>rigid(allSelected(),pivot,new T.Quaternion().setFromAxisAngle(v,angle*RAD)),true)
}
function swatch(a){
 const d=meta(a.id),palette=RF.colors[d.b],chips=Object.keys(palette).filter(k=>!['10322','32','34','36','46','47','79','494','511','128','151','334','383','324','212'].includes(k));
 return '<div class="swatches">'+btn('paint:','↺','mini',rfT("ui.cb3ead2c5"))+chips.map(k=>'<button class="'+(a.c===k?'chosen':'')+'" data-act="paint:'+k+'" title="'+esc(paintLabel(d,k))+'" style="--chip:#'+palette[k]+'"></button>').join('')+("<input style=\"padding:0;width:28px;height:24px\" type=\"color\" data-change=\"paint\" title=\""+rfT("ui.ea8247e52")+"\" value=\"#")+(paint(d,a.c)||'9aa6b2')+'"></div>'
}
function prop3(values,label,prop){
 return '<div class="trio">'+values.map((v,i)=>'<label>'+label+' · '+'XYZ'[i]+'<input type="number" step="any" data-change="'+prop+':'+i+'" value="'+round(v,3)+'"></label>').join('')+'</div>'
}
let detailExpanded=false,paletteExpanded=false,lastSelection='';
function inspector(){
 if(drivePreview){drivePreview=null;sceneParts()}
 if(mode!=='edit'){guideUI();return}
 if(beltDraft)return beltPanel();
 if(cableTool())return wireInspector();
 const a=primary(),d=a&&meta(a.id),sig=[...selection].join('|');
 if(sig!==lastSelection){detailExpanded=paletteExpanded=false;lastSelection=sig}
 const lack=[...stock(project).values()].reduce((s,z)=>s+Math.max(0,-z.rest),0);
 let out=("<div class=\"stepsTop\"><h3>"+rfT("ui.1a4319d95")+"</h3>")+btn('bom',lack?'−'+lack+(" "+rfT("ui.b14248ecf")):RFText.count('count.parts',project.items.length),'mini '+(lack?'warn':''),lack?(rfT("ui.dde0428d9")+" ")+lack+(" "+rfT("ui.b14248ecf")):rfT("engine.3551a28a7"))+ib('addStep','plus',rfT("ui.93c8323d6"))+'</div>';
 if(a){
  const hex=paint(d,a.c)||'929ba6';
  if(['2739A','32293','VX-228-2500-1664','VX-228-2500-1665'].includes(a.id))out+=btn('ballpins',rfT("ui.5e26a4572"),'mini',d.b==='v'?rfT("ui.3b349f4af"):rfT("ui.5f4c50327"));
  if(ballInfo(a))out+=("<div class=\"hingeHelp\">"+rfT("ui.6d4675f6d")+"<br>"+rfT("ui.2271b598e")+"</div>");
  out+='<div class="pickedPart">'+btn('colors','<i class="dot" style="--chip:#'+hex+'"></i>','mini '+(paletteExpanded?'active':''),rfT("ui.c9da76c0b"))+
   '<span title="'+esc(d.name+' · '+a.id)+'">'+esc(selection.size>1?(rfT("ui.dd203abfe")+" ")+selection.size:d.name)+'</span>'+
   ib('details',detailExpanded?'up':'more',rfT("ui.561031df2"))+ib('del','trash',rfT("ui.86ea33aef"))+'</div>';
  if(selection.size===1&&elasticTypes.has(a.id))out+=beltControls(a);
  if(selection.size===1&&a.id==='VX-228-7045')out+=btn('batteryUSB',rfT('app.usb'),'flat mini');
  if(selection.size===1&&!ballInfo(a))out+=sliderMarkup(a);
  if(paletteExpanded)out+='<div class="section compact">'+swatch(a)+'</div>';
  if(detailExpanded){
   const ang=new T.Euler().setFromQuaternion(Q(a.q),'XYZ');
   out+='<div class="section compact">'+prop3(a.p,rfT("engine.b8d125b76"),'loc')+prop3([ang.x/RAD,ang.y/RAD,ang.z/RAD],'°','rot')+
    ("<div class=\"row\"><select data-change=\"axis\" title=\""+rfT("ui.6c6925b48")+"\">")+opts(['X','Y','Z'].map(x=>[x,(rfT("ui.6c6925b48")+" ")+x]),prefs.axis)+("</select><input aria-label=\""+rfT("ui.896df73c5")+"\" title=\""+rfT("ui.04793d6e7")+"\" type=\"number\" value=\"")+prefs.angle+'" data-change="angle">'+btn('rotateMinus','−°','flat')+btn('rotate','+°','flat')+'</div>'+
    '<div class="row">'+btn('hinge',rfT("ui.50f2ed9fc"),'flat mini')+btn('toStep',rfT("ui.03e7f7a09"),'flat mini')+ib('group','link',rfT("ui.fa41c412c"))+'</div>';
   if(d.ports.length)out+=btn('pickpoint',rfT("ui.159f737cf"),'flat mini');
   out+='</div>'
  }
 }
 const hidden=project.items.filter(a=>a.hide).length;
 if(hidden)out+=btn('showall',(rfT("ui.e1ccb000f")+" ")+hidden,'textbtn mini');
 out+='<div id="tree">';
 const plan=nodePlan(project);
 if(editNode)out+='<div class="nodeMode">'+btn('nodeEnd',ic('left')+rfT("ui.d46d9ff1c"),'mini active')+'</div>';
 const rowsByStep=project.steps.map(()=>[]);
 for(let item of project.items)rowsByStep[item.s].push(item);
 for(let [i,s] of project.steps.entries()){
  const n=plan.at[i];
  if(n){
   if(i===n.first){
    const foldedNode=closedNodes.has(n.id);
    out+='<div class="nodeFolder step '+(editNode===n.id?'now':'')+'" data-node="'+n.id+'">'+
     ib('nodeFold:'+n.id,foldedNode?'right':'down',foldedNode?rfT("ui.0741a404b"):rfT("ui.c21d4eda9"))+
     btn('nodeSelect:'+n.id,ic('folder')+'<span>'+esc(n.name)+'</span>','stepLabel',n.name+(" "+rfT("ui.89d6cdfe6")))+
     ib('nodeMenu:'+n.id,'more',rfT("ui.8e08a4dcd"))+'</div>'
   }
   if(closedNodes.has(n.id))continue
  }
  const rows=rowsByStep[i],name=n?fieldText(s,'name')||(rfT("engine.ee899dd5c")+" ")+(i-n.first+1):(s.name?i+1+'. ':'')+stepName(project,i,plan);
  out+='<div class="stepGroup'+(n?' nodeStep':'')+'" data-slot="'+i+'"><div class="step '+(i===stepIdx?'now':'')+'">'+
   ib('fold:'+i,folded.has(i)?'right':'down',folded.has(i)?rfT("ui.0df40d268"):rfT("ui.1c57947fd"))+
   btn('step:'+i,esc(name),'stepLabel',name)+'<small>'+(rows.length+(plan.mounts[i]?.length||0))+'</small>'+ib('moresteps:'+i,'more',rfT("ui.f91e63d23"))+'</div>';
  if(!folded.has(i)&&project.wires?.length)out+=wireList(i);
  if(!folded.has(i))for(const installed of plan.mounts[i]||[]){
   out+='<div class="mounted" data-node="'+installed.id+'">'+btn('nodeSelect:'+installed.id,ic('cube')+'<span>'+esc(installed.name)+'</span>','mini',(rfT("ui.80e8f90fd")+" ")+installed.name)+ib('nodeEdit:'+installed.id,'edit',rfT("ui.dd008e107"))+'</div>'
  }
  if(!folded.has(i))for(let item of rows){
   const info=meta(item.id),hex=paint(info,item.c);
   out+='<div draggable="true" class="leaf '+(selection.has(item.u)?'active ':'')+(item.hide?'hiddenpart':'')+'" data-item="'+item.u+'" title="'+esc(info.name+' · '+item.id)+'"><i class="dot" style="--chip:#'+(hex||'929ba6')+'"></i><span>'+esc((item.g?'▦ ':'')+info.name)+'</span><small>'+esc(item.id)+'</small>'+ib('toggle:'+item.u,item.hide?'plus':'eye',rfT("ui.9f774d708"))+'</div>'
  }
  out+='</div>'
 }
 out+=btn('addStep',ic('plus')+rfT("ui.93c8323d6"),'addStep')+'</div>';
 let scroll=$('tree')?.scrollTop||0;$('right').innerHTML=out;$('tree').scrollTop=scroll
}
// Reassign rows without disturbing the placement, pose or links of a part.
let movingRows=[],overGroup=null;
function resetRows(){
 movingRows=[];overGroup?.classList.remove('dragOver');overGroup=null
}
$('right').ondragstart=e=>{
 const item=e.target.closest('[data-item]');if(!item)return;
 cancelMove();resetRows();
 const u=item.dataset.item;
 movingRows=selection.has(u)?[...selection]:[u];
 e.dataTransfer.effectAllowed='move';e.dataTransfer.setData('text/plain','step|'+u)
};
$('right').ondragover=e=>{
 if(!movingRows.length)return;
 let group=e.target.closest('[data-slot]');
 if(overGroup!==group){overGroup?.classList.remove('dragOver');overGroup=group;group?.classList.add('dragOver')}
 if(group){e.preventDefault();e.dataTransfer.dropEffect='move'}
};
$('right').ondragend=resetRows;
$('right').ondrop=e=>{
 if(!movingRows.length)return;
 const group=e.target.closest('[data-slot]'),ids=movingRows;resetRows();if(!group)return;
 e.preventDefault();safe(()=>assignRows(ids,+group.dataset.slot))
};
function refresh(){
 syncBelts(project);
 if(editNode&&!project.steps.some(t=>t.nodeId===editNode))editNode='';
 if(mode==='edit'&&editNode&&project.steps[stepIdx]?.nodeId!==editNode)editNode='';
 if(mode==='edit'&&!editNode&&project.steps[stepIdx]?.nodeId)stepIdx=nodePlan(project).at[stepIdx].mount;
 selection=new Set([...selection].filter(u=>byUid(u)));stepIdx=clamp(stepIdx,0,project.steps.length-1);
 chromeUI();if(mode==='edit')shelf();sceneParts();inspector()
}
function goStep(i){
 if(mode==='page')return pageGo(i-stepIdx);
 if(i<0||i>=project.steps.length)return;
 const prevNode=project.steps[stepIdx]?.nodeId;
 if(mode==='edit'){editNode=project.steps[i].nodeId||'';closedNodes.delete(editNode)}
 stepIdx=i;selection.clear();pendingPort=null;folded.delete(i);
 if(mode==='edit'){refresh();$('tree').querySelector('.now')?.scrollIntoView({block:'nearest'})}
 else {chromeUI();sceneParts();if(project.steps[i].view||project.steps[i].nodeId!==prevNode)fitStep();else if(project.wires?.some(w=>w.s===i))frame(visible(),false);guideUI();$('sequence').querySelector('.active')?.scrollIntoView({block:'nearest'})}
}
function reorderStep(n){return shiftTreeStep(n-stepIdx)}
function stopPlay(){if(playing){clearInterval(playing);playing=null}const p=document.querySelector('[data-act="play"]');if(p)p.innerHTML=ic('play')+rfT("ui.92bc60f7e")}
function changeMode(m){
 if(mode==='page'&&(paperOrbit||layoutDrag))finishLayoutDrag(null,true);
 cancelMove();if(mode===m)return;stopPlay();if(mode==='edit')lastPose=currentView();
 resetWire();mode=m;editNode='';selection.clear();pendingPort=null;tool='select';
 if(mode==='guide')stepIdx=0;
 paperSection=activeTile='';if(mode==='page'){stepIdx=0;paperIndex=0;styleTab=false;paperPreview=false;chosenLayer='model';pageZoom=100}
 document.body.classList.remove('paperPreview');
 chromeUI();resizeView();refresh();
 if(mode==='edit'&&lastPose)applyView(lastPose);else if(mode==='guide')fitStep()
}
function guideUI(){
 if(mode==='page')return paperUI();
 const stepTitle=document.querySelector('#stepsPane h3');if(stepTitle)stepTitle.textContent=rfT("ui.1a4319d95");
 const plan=nodePlan(project);let h='',sum=0;
 for(let [i,t] of project.steps.entries()){
  const at=assemblyItems(project,i,plan);let n=at.filter(x=>x.s===i).length;sum=at.length;
  h+=btn('step:'+i,'<b>'+esc((t.name?i+1+'. ':'')+stepName(project,i,plan))+'</b><img alt="" data-preview="'+i+("\"><small>"+rfT("ui.158599b9f")+" ")+n+(" "+rfT("ui.7e49b3bd0")+" ")+sum+'</small>',i===stepIdx?'active':'')
 }
 $('sequence').innerHTML=h;
 const cursor=++stamp;
 let thumbnails=[...$('sequence').querySelectorAll('img')];
 let at=0;function next(){
  if(stamp!==cursor||mode==='edit'||at>=thumbnails.length)return;
  let i=at++,im=thumbnails[i];
  im.src=headerArt(assemblyItems(project,i,plan),i,project.steps[i].view,340,185)||'data:,';
  requestAnimationFrame(next)
 }requestAnimationFrame(next);
 const plus=counts(project,stepIdx),c=project.page;
 let rows=plus.map(r=>'<div class="bomline"><img alt="" data-id="'+r.id+'" data-c="'+esc(r.c)+'"><div>'+esc(meta(r.id).name)+'<br><small>'+esc(paintLabel(meta(r.id),r.c))+'</small></div><b>×'+r.n+'</b></div>').join('');
 $('right').innerHTML='<div class="section"><div class="row"><h3>'+esc(stepName(project,stepIdx))+'</h3>'+ib('stepname:'+stepIdx,'edit',rfT("ui.392676723"))+'</div></div>'+
 (plan.mounts[stepIdx]?("<div class=\"section\"><h3>"+rfT("ui.db0126265")+"</h3>")+plan.mounts[stepIdx].map(n=>'<div class="mounted">'+ic('cube')+esc(n.name)+'</div>').join('')+'</div>':'')+
 (project.wires?.some(w=>w.s===stepIdx)?("<div class=\"section\"><h3>"+rfT("rm2.routing")+"</h3>")+project.wires.filter(w=>w.s===stepIdx).map(w=>'<div>'+esc(leadTitle(w,wireMap(project.items),project.kit))+'</div>').join('')+'</div>':'')+
 (rows||!plan.mounts[stepIdx]?("<div class=\"section\"><h3>"+rfT("ui.749559b9b")+"</h3>")+(rows||("<small>"+rfT("ui.ea91cf719")+"</small>"))+'</div>':'');
 $('right').querySelectorAll('img').forEach(observeTile);
 
}
// The payload is optional. Only test for the tiny local marker here. No renderer
// code, workers, WebGL contexts or project data are created by the probe.
const photoSlot={found:false,loading:null};
function canRender(){return photoSlot.found&&!prefs.renderOff}
function photoButton(){
 const b=$('rfPhoto');if(!b)return;
 b.hidden=!canRender();b.title=rfT('render.title');b.setAttribute?.('aria-label',b.title)
}
function photoProbe(){
 if(typeof Image!=='function')return;
 const mark=new Image();
 mark.onload=()=>{photoSlot.found=true;photoButton()};
 mark.onerror=()=>{photoSlot.found=false;photoButton()};
 mark.src='modules/render/mark.svg'
}
function photoOption(){
 return photoSlot.found?'<label class="photoOption"><input type="checkbox" id="enabledPhoto" '+(!prefs.renderOff?'checked':'')+'> '+esc(rfT('render.settings'))+'</label>':'<small>'+esc(rfT('render.missing'))+'</small>'
}
async function openPhoto(){
 if(!canRender()||$('dialog').open)return;
 if(!visible().length&&!window.RFStudio?.hasJobs())return notify(rfT('render.empty'));
 stopPlay();
 if(!window.RFStudio){
  if(photoSlot.loading)return;
  try{await (photoSlot.loading=loadScript('modules/render/studio.js'))}
  catch{return notify(rfT('render.broken'))}
  finally{photoSlot.loading=null}
 }
 if(!canRender()||$('dialog').open)return;
 if(window.RFStudio?.api!==2)return notify(rfT('render.broken'));
 return window.RFStudio.open()
}

function settings(){
 modal(rfT("ui.6744ad4c7"),("<div class=\"grid2\"><label>"+rfT('app.settingsLanguage')+'<select id="langField">'+RFText.choices()+"</select></label><label>"+rfT("ui.553c45f1b")+"<select id=\"themeField\">")+opts([['dark',rfT("ui.bd16b2347")],['light',rfT("ui.8080010c5")]],prefs.light?'light':'dark')+("</select></label><label>"+rfT("ui.2dd965ee9")+"<select id=\"accentField\">")+opts([['green',rfT("ui.a0f6674c8")],['blue',rfT("ui.0deebc3a9")]],prefs.blue?'blue':'green')+("</select></label><label>"+rfT("ui.8bee1c808")+"<select id=\"plane\">")+opts(['XZ','XY','YZ'].map(x=>[x,x]),prefs.plane)+("</select></label><label>"+rfT("ui.a1befac30")+"<input type=\"number\" step=\"any\" id=\"inc\" value=\"")+prefs.increment+'"></label></div>'+photoOption()+'<small>RoboForma 0.1.4 · '+(webGL?'WebGL 2':rfT("ui.5b7b7b8ba"))+' · '+RFText.count('count.models',RF.list.length)+'</small>',rfT("ui.768af6776"),()=>{
  if(photoSlot.found&&$('enabledPhoto'))prefs.renderOff=!$('enabledPhoto').checked;photoButton();
  prefs.light=$('themeField').value==='light';prefs.blue=$('accentField').value==='blue';prefs.plane=$('plane').value;prefs.increment=clamp(+$('inc').value||1,.1,100);remember();if($('langField').value!==RFText.code)uiLanguage($('langField').value);else refresh()
 })
}
// Use a part's name, picture, step and colour in both forms. Keep catalogue
// identifiers in the title for lookup. A view never edits the document.
let study=null;
function partPicture(a){
 const d=meta(a.id);
 return '<img class="lookThumb" data-id="'+esc(a.id)+'" data-c="'+esc(a.c)+'" alt="'+esc(d.name)+'" title="'+esc(d.name+' · '+a.id)+'">'
}
function partNickname(a){
 const same=project.items.filter(b=>b.s===a.s&&b.id===a.id&&a.c===b.c);
 return rfT('engine.step',a.s+1)+(same.length>1?' · '+(same.indexOf(a)+1)+(" "+rfT("ui.beed16881")+" ")+same.length:'')+(a.hide?(" "+rfT("ui.115263954")):'')
}
function pictureName(a){
 return '<div class="lookPiece">'+partPicture(a)+'<div>'+esc(meta(a.id).name)+'<small>'+esc(partNickname(a))+'</small></div></div>'
}
function inspectButton(rows,kind='part',w=null){
 return btn('look:'+kind+':'+rows.map(a=>a.u).join(',')+':'+(w?.u||''),rfT("ui.7788a11e4"),'flat mini',rfT("ui.d9027d617"))
}
function endStudy(){
 if(!study)return;
 const x=study;study=null;freeParts(x.group);x.panel.remove();$('modal').hidden=false;
 $('dialog').style.width=x.width;$('dialog').scrollTop=x.scroll;
 if(x.focus?.isConnected)x.focus.focus({preventScroll:true})
}
$('dialog').addEventListener('cancel',e=>{if(study){e.preventDefault();endStudy()}});
$('dialog').addEventListener('close',endStudy);
function renderStudy(x){
 if(x!==study)return;
 const {group,cam,canvas}=x;
 const size=canvas.width,ratio=canvas.width/canvas.height;
 const d=V([Math.sin(x.az)*Math.cos(x.el),Math.sin(x.el),Math.cos(x.az)*Math.cos(x.el)]);
 const box=x.full?bounds(project.items):x.box;
 const p=fitCamera(cam,box,d,1.16);
 cam.position.sub(p).multiplyScalar(x.scale).add(p);cam.aspect=ratio;cam.updateProjectionMatrix();
 for(const child of group.children)child.visible=x.full||child.userData.studyFocus;
 thumbRenderer.setSize(size,canvas.height,false);thumbRenderer.render(x.scene,cam);
 const ctx=canvas.getContext('2d');ctx.clearRect(0,0,size,canvas.height);ctx.drawImage(thumbRenderer.domElement,0,0,size,canvas.height)
}
function studyParts(action){
 const [,kind,keys,wireId]=action.split(':'),rows=keys.split(',').map(byUid).filter(Boolean);
 if(!rows.length)return;
 const panel=document.createElement('section'),d=$('dialog'),w=project.wires?.find(v=>v.u===wireId);
 const gears=rows.length===2&&rows.every(a=>meta(a.id).gear);
 const scene=new T.Scene(),group=new T.Group(),cam=new T.PerspectiveCamera(29,1.8,.05,48000);lighting(scene);scene.add(group);
 const map=wireMap(project.items),box=bounds(rows),full=kind==='robot';
 for(const a of project.items)if(assets.has(a.id)){
  const chosen=rows.includes(a),o=partObject(a,false,chosen&&kind==='robot',project.items);o.userData.studyFocus=chosen;
  if(!chosen)for(const mesh of o.children){
   const mat=mesh.material=mesh.material.clone();mat.userData.local=true;mat.transparent=true;mat.opacity=.14;mat.depthWrite=false
  }
  group.add(o)
 }
 if(w){const lead=wireBody(w,map,true);lead.userData.studyFocus=true;group.add(lead);for(const q of leadShape(w,map).line)box.expandByPoint(q)}
 panel.className='lookPanel';
 panel.innerHTML='<div class="row">'+btn('lookBack',ic('left')+rfT("ui.f6dab074d"),'flat')+'<h2>'+(w?rfT("ui.3226fe57c"):rows.length>1?rfT("ui.603e2c148"):rfT("ui.c2e8d57da"))+'</h2></div>'+
  '<div class="lookNames">'+rows.map(pictureName).join('')+("</div><canvas width=\"1008\" height=\"560\" aria-label=\""+rfT("ui.6568c9711")+"\"></canvas>")+
  ("<small>"+rfT("ui.5129488f5")+"</small>")+
  '<div class="lookActions">'+btn('lookMode',full?rfT("ui.4cfb9ead7"):rfT("ui.da264ecec"),'flat')+(kind==='robot'?'':btn('lookSelect',w?rfT("ui.f52eadedc"):gears?rfT("ui.81ae1d60e"):rfT("ui.4a74dcc2c"),'solid'))+'</div>';
 const canvas=panel.querySelector('canvas'),x=study={panel,canvas,rows,w,gears,scene,group,cam,box,az:1.04,el:.43,scale:1,full,width:d.style.width,scroll:d.scrollTop,focus:document.activeElement};
 if(gears){
  const axis=driveAxes(project,rows[0])[0];
  if(axis){x.az=Math.atan2(axis.n.x,axis.n.z);x.el=Math.asin(clamp(axis.n.y,-1,1))}
 }
 $('modal').hidden=true;d.appendChild(panel);d.style.width='min(720px,92vw)';panel.querySelectorAll('img').forEach(observeTile);
 let hold=null,pending=false;
 const paint=()=>{if(!pending){pending=true;requestAnimationFrame(()=>{pending=false;renderStudy(x)})}};
 canvas.onpointerdown=e=>{hold=[e.clientX,e.clientY,x.az,x.el];canvas.setPointerCapture(e.pointerId)};
 canvas.onpointermove=e=>{if(!hold)return;x.az=hold[2]-(e.clientX-hold[0])*.012;x.el=clamp(hold[3]+(e.clientY-hold[1])*.012,-1.56,1.56);paint()};
 canvas.onlostpointercapture=canvas.onpointerup=()=>hold=null;
 canvas.onwheel=e=>{e.preventDefault();x.scale=clamp(x.scale*Math.exp(e.deltaY*.0012),.42,3);paint()};
 renderStudy(x)
}
function studyAction(k,el){
 if(!study)return;
 if(k==='lookMode'){
  study.full=!study.full;study.scale=1;el.textContent=study.full?rfT("ui.4cfb9ead7"):rfT("ui.da264ecec");
  return renderStudy(study)
 }
 const {rows,w,gears}=study;endStudy();
 if(k!=='lookSelect')return;
 $('dialog').close();
 if(mode!=='edit')changeMode('edit');
 editNode='';setTool('select');selection.clear();
 const teeth=a=>meta(a.id).teeth||0;
 const pick=gears?[rows.reduce((a,b)=>teeth(a)>=teeth(b)?a:b)]:rows;
 for(const a of pick)selection.add(a.u);
 stepIdx=pick.at(-1).s;refresh();
 if(w)wireAction('edit/'+w.u);
 controls.target.copy(fitCamera(camera,bounds(rows),gears&&driveAxes(project,pick[0])[0]?.n||camera.position.clone().sub(controls.target),1.32));controls.update();schedule();
 if(rows.some(a=>a.hide))notify(rfT("ui.5957ad1c4"))
}
const sensorRoles=['light','color','sonar','gyro','touch','camera'];
function roleHelp(row){
 const role=row?.querySelector('[id^="role_"]')?.value;if(!role)return;
 const sensor=sensorRoles.includes(role),motor=role==='motor';
 row.querySelector('.portField').hidden=!(sensor||motor);
 row.querySelector('.aimField').hidden=!sensor;
 row.querySelector('.revField').hidden=!motor
}
function robotDialog(){
 const r=project.robot,items=selection.size?allSelected():project.items;
 const choices=[['EV3','LEGO EV3'],['NXT','LEGO NXT'],['SPIKE','LEGO SPIKE'],['E6','ZMROBO E6'],['M6','ZMROBO M6'],['E7','ZMROBO E7'],['IQ1','VEX IQ 1'],['IQ2','VEX IQ 2']];
 // Retain a legacy export profile only in the project that used it.
 if(r.controller==='UNO')choices.push(['UNO',rfT("ui.27a410319")]);
 const separate=project.items.find(a=>wireHub(a)&&!ctrlById[a.id]);
 let html=separate&&!project.items.some(a=>ctrlById[a.id])?'<p>'+esc(meta(separate.id).name)+(" "+rfT("ui.0a92515f5")+"</p>"):'';
 html+=("<div class=\"grid2\"><label>"+rfT("ui.4345d2c07")+"<select id=\"controller\">")+opts(choices,r.controller)+("</select></label><label>"+rfT("ui.efb32a208")+"<select id=\"front\">")+opts(['+X','-X','+Z','-Z'].map(x=>[x,x]),r.front)+'</select></label></div>';
 html+=("<details class=\"lookDetails\"><summary>"+rfT("ui.56dfa1a67")+"</summary><div class=\"grid2\">");
 for(let [k,t] of Object.entries({diameter:rfT("ui.a36bae075"),track:rfT("ui.9601f054b"),mass:rfT("ui.56d0ded57"),rpm:rfT("ui.31385c449"),gear:rfT("ui.788fb2ebc")}))html+='<label>'+t+'<input type="number" min="0.01" step="any" id="r_'+k+'" value="'+r[k]+'"></label>';
 html+='</div></details><div><h3>'+(selection.size?rfT("ui.37bf670ff"):rfT("ui.f16b10036"))+("</h3>"+rfT("ui.c0362d78c")+"</div>");
 const rows=items.filter(a=>selection.size||a.role!=='part'||['Электроника','Колёса'].includes(meta(a.id).cat));
 const kind=a=>a.role==='controller'?0:a.role==='motor'?1:meta(a.id).cat==='Электроника'?2:3;
 rows.sort((a,b)=>kind(a)-kind(b)||compareParts(meta(a.id),meta(b.id))||a.s-b.s);
 const roles=Object.entries({...roleTitle,part:rfT("ui.35c74abad"),light:rfT("ui.c4af672ff"),color:rfT("ui.66b73b662"),sonar:rfT("ui.2983f3ef4"),touch:rfT("ui.db2516b64")});
 html+=rows.map(a=>'<div class="robotDevice"><div>'+pictureName(a)+inspectButton([a],'robot')+("</div><label>"+rfT("ui.ab51a3ace")+"<select class=\"robotRole\" id=\"role_")+a.u+'">'+opts(roles,a.role)+'</select></label>'+
  ("<label class=\"portField\">"+rfT("ui.84543ec4e")+"<input maxlength=\"6\" autocomplete=\"off\" id=\"port_")+a.u+'" value="'+esc(a.port)+'"></label>'+
  ("<label class=\"aimField\">"+rfT("ui.559a1aa7e")+"<select id=\"aim_")+a.u+'">'+opts([['auto',rfT("ui.5695330ff")],['forward',rfT("ui.5729ed0a4")],['back',rfT('ui.backward')],['left',rfT("ui.b52750122")],['right',rfT("ui.85d9486df")],['down',rfT("ui.7e3eb48e2")],['up',rfT("ui.7032fca89")]],a.aim||'auto')+'</select></label>'+
  '<label class="revField"><input type="checkbox" id="rev_'+a.u+'" '+(a.rev?'checked':'')+("> "+rfT("ui.872e9a16a")+"</label></div>")).join('')||("<small>"+rfT("ui.73dd2ec43")+"</small>");
 html+=("<details class=\"lookDetails\"><summary>"+rfT("ui.995d7ce3f")+"</summary>"+rfT("ui.288b1a18d")+"</details>");
 modal(rfT("ui.be2ac8654"),html,rfT("ui.4864057d6"),()=>change(()=>{
  r.controller=$('controller').value;r.front=$('front').value;
  for(let k of ['diameter','track','mass','rpm','gear'])r[k]=clamp(+$('r_'+k).value||r[k],.01,100000);
  for(let a of rows){a.role=$('role_'+a.u).value;a.port=$('port_'+a.u).value.trim().toUpperCase();a.rev=$('rev_'+a.u).checked;a.aim=$('aim_'+a.u).value}
 }),true);
 $('modal').querySelectorAll('img').forEach(observeTile);
 for(const el of $('modal').querySelectorAll('.robotDevice')){roleHelp(el);el.querySelector('.robotRole').onchange=()=>roleHelp(el)}
}
function checkModel(){
 const {pairs,copies,partial}=findClashes(project),map=wireMap(project.items);
 const todo=[],maybe=[],stockRows=[],portRows=[];
 const card=(title,how,rows,kind='part',w=null)=>'<div class="lookCard"><div class="lookCardText"><b>'+esc(title)+'</b><div>'+esc(how)+'</div></div>'+
 '<div class="lookNames">'+rows.map(pictureName).join('')+'</div><div class="lookActions">'+inspectButton(rows,kind,w)+(kind==='port'?btn('fixPort:'+rows.map(a=>a.u).join(','),rfT("ui.52aeea0b7"),'flat mini'):'')+'</div></div>';
 for(const a of project.items)if(a.belt){
  const path=beltCache.get(a);if(!path)continue;
  const warning=path.error?beltText(path.error):path.stretch<-.1?beltText('slack',round(path.rest-path.length,1)):path.wide?beltText('wide'):'';
  if(warning)maybe.push(card(beltText('name'),warning,[a,...a.belt.map(byUid).filter(Boolean)]))
 }
 for(const parts of copies)todo.push(card(rfT("ui.2c81e6314"),rfT("ui.2f9a048f3"),parts));
 for(const parts of pairs){
  const gears=parts.every(a=>meta(a.id).gear);
  const title=(rfT("engine.ee899dd5c")+" ")+(parts[1].s+1)+(gears?(" "+rfT("ui.a8d08e00c")):(" "+rfT("ui.31750b7f3")));
  const tip=gears?rfT("ui.c1de3d3a3"):rfT("ui.382057731");
  maybe.push(card(title,tip,parts))
 }
 for(const w of project.wires||[]){
  const mm=leadShape(w,map).mm,len=leadSize(w,mm,map,project),hit=leadCrossing(w,map);
  const title=(rfT("engine.ee899dd5c")+" ")+(w.s+1)+(" "+rfT("ui.f27e30f8d")),ends=[map.get(w.from.u),map.get(w.to.u)];
  if(hit){
   const segment=!w.via.length?'':hit.seg===1?(" "+rfT("ui.6eceb88f0")):hit.seg>w.via.length?(" "+rfT("ui.5e6631ab6")):(" "+rfT("ui.05c77b2d0")+" ")+(hit.seg-1)+(" "+rfT("ui.a59e2c242")+" ")+hit.seg;
   maybe.push(card(title+(" "+rfT("ui.acf08f0d5")),rfT("ui.3aa8890ad")+segment+rfT("ui.c7de958c0"),[...new Set([...ends,hit.part])],'wire',w))
  }
  if(wireFamily(ends[0])==='mind'&&(!len||mm>len))todo.push(card(title+(" "+rfT("ui.8d32088e0")),rfT('ui.cableShort',Math.ceil(mm)),ends,'wire',w))
 }
 const needed=[...stock(project).values()].filter(b=>b.rest<0);
 for(const a of needed)stockRows.push('<div class="lookPiece">'+partPicture(a)+'<div>'+esc(meta(a.id).name)+'<small>'+esc(paintLabel(meta(a.id),a.c))+("</small></div><b>"+rfT("ui.d847f71dc")+" ")+(-a.rest)+(" "+rfT("ui.b14248ecf")+"</b></div>"));
 const devices=new Map();
 for(const a of project.items)if(a.role==='motor'||sensorRoles.includes(a.role)){
  const code=a.port.trim().toUpperCase(),shared=['IQ1','IQ2','SPIKE'].includes(project.robot.controller);
  const key=(a.role==='motor'&&!shared?'motor':'input')+(/^[A-F]$/.test(code)?code.charCodeAt(0)-64:code.replace(/^[PS](?=\d)/,''));
  if(!code)portRows.push(card(rfT("ui.2466ad4b4"),rfT("ui.1b021c0bd"),[a],'port'));
  else if(devices.has(key))portRows.push(card(rfT("ui.b8dfadb17"),rfT('ui.portBusy',code),[devices.get(key),a],'port'));
  else devices.set(key,a)
 }
 const group=(title,rows,open=false)=>rows.length?'<details class="lookDetails" '+(open?'open':'')+'><summary>'+title+' · '+rows.length+'</summary>'+rows.join('')+'</details>':'';
 let top=!project.items.length?rfT("ui.6c0fa5d34"):todo.length?rfT("ui.6ee880ac0"):maybe.length?rfT("ui.f15144883"):portRows.length?rfT("ui.f37cf86fc"):needed.length?rfT("ui.8699be70c"):partial?rfT("ui.572a49c86"):rfT("ui.ddc776653");
 const noPoints=counts(project).filter(d=>!isCable(d.id)&&!elasticTypes.has(d.id)&&!meta(d.id).ports.length);
 const note=partial?rfT("ui.ebe8856e8"):rfT("ui.580400a38");
 let html='<div class="lookHead"><b>'+top+("</b><small>"+rfT("ui.be0d26325")+" ")+project.items.length+(" "+rfT("ui.c98de0c6c")+" ")+project.links.length+'</small></div>'+todo.join('')+
  group(rfT("ui.5f6d9fac5"),maybe,!todo.length)+group(rfT("ui.28057c81e"),portRows,!todo.length&&!maybe.length)+group(rfT("ui.6c6c8274f"),stockRows)+
  (noPoints.length?("<details class=\"lookDetails\"><summary>"+rfT("ui.83b936511")+"</summary>"+rfT("ui.6814b9335")+" ")+noPoints.map(a=>esc(meta(a.id).name)).join(', ')+'.</details>':'')+
  '<small>'+note+'</small>';
 modal(rfT("ui.f56c05745"),html);$('modal').querySelectorAll('img').forEach(observeTile)
}

function featureDialog(){
 let a=primary();if(!a)return;
 let pts=meta(a.id).ports,option=(x,i)=>[i,'№'+(i+1)+' · '+pointName(x.t)+' · '+x.p.map(n=>round(n,1)).join(' / ')];
 let group=project.items.filter(t=>inWorkspace(t)&&!selection.has(t.u)&&meta(t.id).b===meta(a.id).b&&meta(t.id).ports.length);
 if(!group.length)return notify(rfT("ui.b66c83623"));
 modal(rfT("ui.835000bca"),("<label>"+rfT("ui.ce8da075f")+" ")+esc(a.id)+'<select id="port1">'+opts(pts.map(option),0)+("</select></label><label>"+rfT("ui.1f3b61d15")+"<select id=\"targetPart\">")+opts(group.map(t=>[t.u,'№'+(project.items.indexOf(t)+1)+' · '+t.id+' · '+meta(t.id).name]),group[0].u)+("</select></label><label>"+rfT("ui.e87471893")+"<select id=\"port2\"></select></label><label>"+rfT("ui.f4cf31653")+"<input id=\"twist\" type=\"number\" value=\"0\"></label><label><input id=\"flip\" type=\"checkbox\">"+rfT("ui.f5da94c7e")+"</label>"),rfT("ui.008f44953"),()=>{
  let t=byUid($('targetPart').value);if(!$('port2').value)throw Error(rfT("ui.46159a671"));
  let j=+$('port2').value;
  if(project.links.some(l=>(l.a===t.u&&l.i===j||l.b===t.u&&l.j===j)&&!selection.has(l.a)&&!selection.has(l.b)))throw Error(rfT("engine.e5874cadd"));
  change(()=>mate(project,allSelected(),a,+$('port1').value,t,j,$('flip').checked,+$('twist').value||0))
 });
 const update=()=>{let t=byUid($('targetPart').value),used=occupiedPorts(project,selection),v=meta(t.id).ports.map((x,i)=>!used.has(slotKey(t,i))&&!used.has(slotKey(a,+$('port1').value))&&can(pts[+$('port1').value].t,x.t)?option(x,i):null).filter(Boolean);$('port2').innerHTML=opts(v,v[0]?.[0])||("<option value=\"\">"+rfT("ui.6412b6d4a")+"</option>")};$('port1').onchange=$('targetPart').onchange=update;update()
}
function kitGroupTitle(id){
 return rfT('rm2.group').replace('%s',({'lego-all':'LEGO','zmrobo-all':'ZMROBO','vex-all':'VEX IQ'})[id])
}
function dialogsStock(){
 const current=kitSelection(project);
 const ids=Object.keys(RF.kits).filter(k=>!Object.hasOwn(legacyCombos,k));
 const groups=[['l','LEGO'],['z','ZMROBO'],['v','VEX IQ']];
 const row=k=>{
  const label=groupKits.has(k)?kitGroupTitle(k):RFText.kit(k,RF.kits[k].name);
  const title=groupKits.has(k)?'':k.replace(/-1$/,'');
  return '<div class="kitChoice" data-set="'+esc(k)+'"><label><input type="checkbox" '+(current.has(k)?'checked':'')+'><span>'+esc(label)+(title&&!label.includes(title)?'<small> '+esc(title)+'</small>':'')+'</span></label>'+(groupKits.has(k)?'<b>∞</b>':'<input aria-label="'+esc(label)+'" type="number" min="1" max="100" step="1" value="'+(current.get(k)||1)+'">')+'</div>'
 };
 const html='<label id="allChoice"><input type="checkbox" id="everyKit">'+esc(rfT('rm2.every'))+'</label>'+
 groups.map(([brand,name])=>{
   const full=[...groupKits].find(([,b])=>b===brand)[0];
   return '<section><h3>'+name+'</h3>'+row(full)+ids.filter(id=>RF.kits[id].b===brand).map(row).join('')+'</section>'
 }).join('');
 modal(rfT('rm2.kits'),'<div id="kitChoices"><p>'+esc(rfT('rm2.hint'))+'</p><input type="search" id="kitSearch" placeholder="'+esc(rfT('rm2.filter'))+'"><div id="kitOptions">'+html+'</div><div class="row"><button id="unpick" type="button">'+esc(rfT('rm2.clear'))+'</button><output id="kitCount"></output></div><label><input id="strict" type="checkbox" '+(project.strict?'checked':'')+'>'+esc(rfT("ui.e659d7806"))+'</label></div>',rfT("ui.768af6776"),()=>change(()=>{
  const chosen=new Map();
  for(const r of rows)if(r.querySelector('input').checked)chosen.set(r.dataset.set,clamp(Math.floor(Number(r.querySelector('[type=number]')?.value))||1,1,100));
  applyKits(project,chosen);
  project.strict=chosen.size>0&&$('strict').checked;favoritesOnly=false;
  $('query').value='';$('category').value='';
 }),true);
 const rows=Array.from($('kitOptions').querySelectorAll('[data-set]'));
 const every=$('everyKit'),box=r=>r.querySelector('input[type=checkbox]');
 const brand=r=>groupKits.get(r.dataset.set)||RF.kits[r.dataset.set]?.b;
 function recount(){
  const n=rows.filter(r=>box(r).checked).length;
  every.checked=n===0;
  $('kitCount').textContent=n?rfT('rm2.selected')+' · '+n:rfT('rm2.all');
  $('strict').disabled=!n
 }
 function clear(){for(const r of rows)box(r).checked=false;recount()}
 $('kitSearch').oninput=e=>{
  const term=e.target.value.toLowerCase().trim();
  for(const r of rows)r.hidden=!(r.dataset.set+' '+r.textContent+' '+r.parentElement.querySelector('h3').textContent).toLowerCase().includes(term);
  for(const g of $('kitOptions').querySelectorAll('section'))g.hidden=!g.querySelector('.kitChoice:not([hidden])')
 };
 $('unpick').onclick=clear;
 $('kitOptions').oninput=e=>{
  if(e.target===every)return clear();
  const r=e.target.closest('[data-set]');if(!r)return;
  if(e.target.type==='number')box(r).checked=true;
  if(box(r).checked)for(const other of rows){
   if(other!==r&&brand(other)===brand(r)&&(groupKits.has(r.dataset.set)||groupKits.has(other.dataset.set)))box(other).checked=false
  }
  recount()
 };
 recount()
}
function bom(){
 let b=stock(project);
 modal(rfT("engine.3551a28a7"),counts(project).map(r=>{
  let d=meta(r.id),entry=b.get(r.id+'|'+r.c),lack=entry&&entry.rest<0?(" "+rfT("ui.289e4f96f")+" ")+(-entry.rest):'';
  return '<div class="bomline"><img alt="" data-id="'+d.id+'" data-c="'+esc(r.c)+'"><div>'+esc(d.name)+'<br><small>'+esc(d.id+' '+paintLabel(d,r.c))+'</small><span class="warn">'+esc(lack)+'</span></div><b>×'+r.n+'</b></div>'
 }).join('')||rfT("ui.b1aab96ec"),rfT("ui.152160350"),()=>csvExport(project));$('modal').querySelectorAll('img').forEach(observeTile)
}
function changeProp(el){
 if(el.dataset.change==='shaft'&&!drivePreview)return;
 if(el.dataset.change.startsWith('wire:'))return wireChange(el);
 if(el.dataset.change.startsWith('print:'))return printChange(el);
 const [k,v]=el.dataset.change.split(':'),a=primary(),val=el.value;
 if(['axis','angle','increment','plane'].includes(k)){prefs[k]=k==='increment'?clamp(+val||1,.1,100):k==='angle'?clamp(+val||90,-360,360):val;remember();chromeUI();return}
 if(k==='bearing'){if(a)drivePick=a.u+'/'+val;return inspector()}
 if(k==='shaft'){if(drivePreview?.el===el&&$('right').contains(el))commitDrive(Number(val));return}
 if(k==='paint')return act('paint:'+val);
 if(k==='loc'||k==='rot'){
  if(!a||!Number.isFinite(+val)||Math.abs(+val)>50000)return;
  change(()=>{const n=+v;
   if(k==='loc'){let diff=+val-a.p[n];for(let o of allSelected())o.p[n]=round(o.p[n]+diff,5)}
   else {const old=Q(a.q),r=new T.Euler().setFromQuaternion(old);r['xyz'[n]]=+val*RAD;rigid(allSelected(),V(a.p),new T.Quaternion().setFromEuler(r).multiply(old.invert()))}
  },true);return
 }
 let s=project.steps[stepIdx];
 change(()=>{if(k==='layout')project.page.layout=+val;if(k==='page')project.page[v]=el.checked;if(k==='arrow')s.arrow=val})
}
async function act(action,el){
 if(action.startsWith('belt:'))return beltAction(action.slice(5));
 if(beltDraft&&!['zin','zout','view','angle','focus','home'].includes(action.split(':')[0]))beltAction('cancel');
 if(action.startsWith('wire:'))return wireAction(action.slice(5));
 if(action.startsWith('print:'))return printAction(action.slice(6),el);
 const [k,s]=action.split(':');
 if(drag||held){
  if(k==='rotate'||k==='rotateMinus')return keyDraft('KeyR',k==='rotateMinus');
  if(['undo','redo'].includes(k))return cancelMove();
  if(!['zin','zout','view','angle','focus','home'].includes(k))cancelMove()
 }
 const a=primary(),i=stepIdx;
 if(k==='makeNode'||k.startsWith('node'))return nodeCommand(k,s,el);
 if(k==='mountNode')return moveNodeTo(s,+action.split(':')[2]);
 if(k==='copyParts')return copyParts();
 switch(k){
 case 'insertMode':case 'swapMode':replaceMode=k==='swapMode'&&selection.size===1;return chromeUI();
 case 'split':return splitDialog();
 case 'photo':$('artUpload').value='';$('artUpload').click();return;
 case 'noPhoto':return change(()=>project.steps[i].photo='');
 case 'foldShelf':return foldShelfSection(el);
 case 'details':detailExpanded=!detailExpanded;paletteExpanded=false;return inspector();
 case 'colors':paletteExpanded=!paletteExpanded;detailExpanded=false;return inspector();
 case 'last':if(window.RoboMostNative?.embedded)return window.formaLastRequest?.();return safeguard(()=>{const prev=readStorage('rf-current');if(!prev?.items?.length)return notify(rfT("ui.0c0091eab"));registerCustom(prev?.custom);return openModel(validate(prev))});
 case 'stock201':return modal('Роботы из 3D', '<div style="display:grid;gap:6px;max-height:62vh;overflow:auto">'+RF.stock.map((r,i)=>btn('pickstock:'+i,esc(r.title)+' · '+r.items.length)).join('')+'</div>');
 case 'pickstock':$('dialog').close();return safeguard(()=>openModel(stockModel(+s),true));
 case 'files':return menu(el,[['stock201','Роботы из 3D…'],['new',rfT("ui.5f010f078")],['open',rfT("ui.30bd25c1a")],['last',rfT("ui.02fe23bb2")],['save',rfT("ui.55e775757")],['rename',rfT("ui.715e8f0c3")],null,['examples',rfT('render.examples')]]);
 case 'photoStudio':return openPhoto();
 case 'export':return menu(el,[...(canRender()?[['photoStudio',rfT('render.title')+'…'],null]:[]),['rm',rfT("ui.5e402d26d")],['out:zm3d',rfT("ui.d0adf69fb")],['out:kit',rfT("ui.9f873c403")],['out:glb',rfT("ui.1ffdfa33f")],['stepout',rfT("ui.918e705e7")],null,['text',rfT("ui.4eb90e7e7")],['print',rfT("ui.73a93ea82")],['bom',rfT("ui.f9ffdcdd1")]]);
 case 'options':return settings();case 'help':return modal(rfT("ui.76c64d539"),("<b>"+rfT("ui.930d47253")+"</b><p>"+rfT("ui.a4789b95e")+"</p><p>"+rfT("ui.9707d2330")+"</p><b>"+rfT("ui.82869aea9")+"</b><p>"+rfT("ui.40edf5e70")+"</p><b>"+rfT("ui.457969b00")+"</b><p>"+rfT("ui.62724b3c1")+"</p><b>"+rfT("ui.5a15a8096")+"</b><p>"+rfT("ui.b2075be03")+"</p><b>"+rfT("engine.a71a775fd")+"</b><p>"+rfT("ui.d52b26958")+"</p><b>"+rfT("ui.0e54bc252")+"</b><p>"+rfT("ui.c24b71c33")+"</p><b>"+rfT("ui.3293ac18d")+"</b><p>"+rfT("ui.bfd6ff991")+"</p><b>"+rfT("ui.a4c6b9909")+"</b><p>"+rfT("ui.c0507d91e")+"</p><b>"+rfT("ui.c89fec446")+"</b><p>"+rfT("ui.e1bc08c84")+"</p><b>"+rfT("ui.e88597e10")+"</b><p>"+rfT("ui.407bfab3f")+"</p>"));
 case 'new':return safeguard(()=>replaceProject(fresh()));
 case 'sample':return safeguard(()=>openModel(sample(s)));
 case 'rename':return ask(rfT("ui.1d6f6875c"),rfT("ui.3de49828e"),fieldText(project,'title'),t=>{if(t)change(()=>{delete project.titleKey;project.title=t})});
 case 'open':return safeguard(()=>{$('upload').value='';$('upload').click()});
 case 'savefirst':case 'save':if(window.formaSaveRequest){window.formaSaveRequest();return}saveBytes(fileStem()+'.rforma',projectFile(project),'application/json');dirty=false;chromeUI();if(k==='savefirst')$('dialog').close();return;
 case 'ports':return robotDialog();case 'ballpins':{
  const k=project.kit,system=primary()&&meta(primary().id).b;
  if(system==='v'){
   if(!['v','*'].includes(project.brand))return notify(rfT("ui.e76bcbab5"));
   favoritesOnly=false;$('category').value='';$('query').value='228-2500-1660';return shelf(true)
  }
  if(k&&!kitRows(project).some(r=>r[0]==='6628'||r[0]==='2736')){notify(rfT("ui.82605bf2a"));return}
  if(!['l','*'].includes(project.brand)){notify(rfT("ui.f813a6066"));return}
  favoritesOnly=false;$('category').value='';$('query').value=rfT("ui.8ea466d31");return shelf(true)
 }case 'fav':favoritesOnly=!favoritesOnly;return shelf(true);case 'kits':return dialogsStock();
 case 'yes':{let fn=modalAction;if(fn&&(await fn())===false)return;if($('dialog').open&&fn===modalAction)$('dialog').close();return}
 case 'cancel':return $('dialog').close();
 case 'del':return removeSelected();case 'clone':return duplicate();case 'undo':return undo();case 'redo':return undo(true);
 case 'shaft':return commitDrive(+s);
 case 'rotate':return rotatePicked();case 'rotateMinus':return rotatePicked(prefs.axis,-prefs.angle);case 'hinge':return rotatePicked(prefs.axis,prefs.angle,true);
 case 'pickpoint':return featureDialog();
 case 'paint':if(a)change(()=>{for(let x of allSelected())x.c=s||(meta(x.id).b==='v'?meta(x.id).default:'');allowedStock(project)});return;
 case 'group':if(!a)return;return change(()=>{let g=a.g&&allSelected().every(x=>x.g===a.g)?'':uid();allSelected().forEach(x=>x.g=g)});
 case 'hide':case 'toggle':case 'showall':return change(()=>{for(let x of project.items)if(k==='showall'||(k==='toggle'?x.u===s:selection.has(x.u)))x.hide=k==='showall'?false:!x.hide;selection.clear()});
 case 'look':return studyParts(action);
 case 'lookMode':case 'lookBack':case 'lookSelect':return studyAction(k,el);
 case 'fixPort':selection=new Set(s.split(',').filter(byUid));if(mode==='edit')refresh();return robotDialog();
 case 'check':return checkModel();case 'bom':return bom();
 case 'focus':case 'home':if(k==='home'){$('viewname').dataset.view='iso';$('viewname').textContent=cameraLabels.iso}return frame(visible(),k==='home');
 case 'batteryUSB':if(a?.id==='VX-228-7045'){$('viewname').dataset.view='usb';$('viewname').textContent=rfT('ui.usbView');frame([a],false,direction(a,[0,-.08,1]))}return;
 case 'view':return menu(el,[['angle:iso',rfT("ui.63581fc3e")],['angle:top',rfT("ui.aa6b22c2d")],['angle:bottom',rfT("ui.fa1881309")],['angle:front',rfT("ui.f9a94d1b5")],['angle:back',rfT("ui.92a951c1f")],['angle:side',rfT("ui.600c48eb0")],['angle:left',rfT("ui.4af2530fc")]]);
 case 'angle':$('viewname').dataset.view=s;$('viewname').textContent=el.textContent;return frame(visible(),false,V(presets[s]));
 case 'zin':case 'zout':camera.position.sub(controls.target).multiplyScalar(k==='zin'?.8:1.25).add(controls.target);controls.update();return;
 case 'moresteps':{
  if(s!=null&&+s!==stepIdx){const rect=el.getBoundingClientRect();goStep(+s);el={getBoundingClientRect:()=>rect}}
  return menu(el,[['stepname:'+stepIdx,rfT("ui.fc2609e61")],['earlier',rfT("ui.21895c3da")],['later',rfT("ui.a5d3e8463")],['split',rfT("ui.a60ead19f")],['deleteStep',rfT("ui.ed557802e")],['showall',rfT("ui.0f7e1a95c")]])}
 case 'stepname':return ask(rfT("ui.fc2609e61"),rfT("ui.3de49828e"),fieldText(project.steps[+s],'name'),t=>change(()=>{delete project.steps[+s].nameKey;project.steps[+s].name=t}));
 case 'step':return goStep(+s);case 'back':return goStep(i-1);case 'forward':return goStep(i+1);
 case 'addStep':return insertTreeStep();
 case 'earlier':return reorderStep(i-1);case 'later':return reorderStep(i+1);
 case 'fold':folded.has(+s)?folded.delete(+s):folded.add(+s);return inspector();
 case 'deleteStep':return deleteTreeStep();
 case 'toStep':{
  const plan=nodePlan(project);
  return menu(el,project.steps.map((t,j)=>['assign:'+j,stepName(project,j,plan)]))
 }
 case 'assign':return assignRows([...selection],+s);
 case 'play':if(playing)return stopPlay();if(stepIdx===project.steps.length-1)goStep(0);el.textContent=rfT("ui.03498e395");playing=setInterval(()=>stepIdx===project.steps.length-1?stopPlay():goStep(stepIdx+1),2300);return;
 case 'camera':if(mode==='page')return notify(rfT("ui.977c1ce47"));change(()=>{
  const t=project.steps[i];t.view=currentView();
  if(!t.locked&&!pagePlan().some(pg=>pg.steps.includes(i)&&project.page.sheets?.[pg.key]?.locked)){
   setOwnView(i,true);
   Object.assign(t.sty??={},{camera:'auto',rx:0,ry:0,rz:0,roll:0})
  }
 });notify(rfT("ui.192e9221c"));return;
 case 'text':saveBytes(fileStem()+'.txt','\uFEFF'+instruction(project),'text/plain;charset=utf-8');return;
 case 'print':return printDoc();
 case 'stepout':return stepDialog();case 'rm':return rmDialog();case 'out':return exportFile(s)
 }
}
document.addEventListener('pointerdown',e=>{if(!e.target.closest('#menu'))$('menu').hidden=true});
document.addEventListener('click',e=>safe(()=>{
 let b=e.target.closest('button');
 if(!b){let row=e.target.closest('[data-item]');if(row){
  const a=byUid(row.dataset.item);
  if(a&&!e.shiftKey&&!e.ctrlKey)editNode=project.steps[a.s].nodeId||'';
  return selectItem(row.dataset.item,e.shiftKey||e.ctrlKey)
 }let frame=e.target.closest('[data-action]');if(frame)return goStep(+frame.dataset.action);return}
 if(b.closest('#menu')){subMenuRect={el:b,rect:b.getBoundingClientRect()};$('menu').hidden=true}
 if(b.dataset.act)return act(b.dataset.act,b);
 if(b.dataset.flag){let f=b.dataset.flag;prefs[f]=!prefs[f];remember();chromeUI();if(drag){if(f==='grid')rebuildGrid();showDraft();return}sceneParts();return}
 if(b.dataset.key)return addPiece(b.dataset.key,b.dataset.color,e,b);
 if(b.dataset.mode)return changeMode(b.dataset.mode);
 if(b.dataset.tool)return setTool(b.dataset.tool)
}));
document.addEventListener('change',e=>{if(e.target.dataset.change)safe(()=>changeProp(e.target))});
$('category').onchange=$('query').oninput=()=>shelf(true);
$('shelf').oncontextmenu=e=>{let id=e.target.closest('.tile')?.dataset.key;if(!id)return;e.preventDefault();prefs.favorites=prefs.favorites.includes(id)?prefs.favorites.filter(x=>x!==id):[...prefs.favorites,id];remember();shelf()};
$('shelf').ondragstart=e=>{
 let t=e.target.closest('.tile');if(!t||replaceMode){e.preventDefault();return}
 e.dataTransfer.setData('text/plain','rf|'+t.dataset.key+'|'+t.dataset.color);
 safe(()=>addPiece(t.dataset.key,t.dataset.color,e,t))
};
$('shelf').ondragend=()=>{if(drag?.kind==='new'&&!drag.placeWhenReady)cancelMove()};
$('upload').onchange=e=>{if(e.target.files[0])safe(()=>openFile(e.target.files[0]))};
document.addEventListener('keydown',e=>safe(()=>{
 if($('dialog').open){if(e.key==='Enter'&&e.target.id==='answer')return act('yes');return}
 if(e.key==='Escape'&&!$('menu').hidden){$('menu').hidden=true;e.preventDefault();return}
 if(e.target.closest('input,textarea,select,[contenteditable=true]'))return;
 const mapped=RFKeys.translate(e,{mode,drag,selected:!!selection.size,wire:cableTool(),belt:!!beltDraft});
 if(!mapped)return;
 e=mapped;
 const key=e.code,ctrl=e.ctrlKey||e.metaKey;
 if(beltDraft){
  const keyAction={Escape:'cancel',Backspace:'back',Delete:'back',Enter:'finish'}[key];
  if(keyAction){e.preventDefault();beltAction(keyAction)}return
 }
 if(cableTool()&&wireKey(e))return;
 if(mode==='edit'&&key==='KeyW'&&!drag&&!ctrl&&!selection.size)return setTool('wire');
 if(drag?.kind==='pivot'&&key==='Tab'){e.preventDefault();return keyDraft(key)}
 if(key==='Escape'&&(drag||held)){e.preventDefault();return cancelMove()}
 if(mode==='edit'&&drag&&!ctrl){
  if(rotationKeys[key]||moveKeys.includes(key)||key==='KeyR'){e.preventDefault();return keyDraft(key,e.shiftKey)}
  if(key==='Enter'){e.preventDefault();return placeDraft()}
  if(key==='ShiftLeft'||key==='ShiftRight'){if(drag.mouse){drag.mouse.shiftKey=true;showDraft()}return}
  if(key==='Delete'||key==='Backspace'){e.preventDefault();return cancelMove()}
 }
 if(key==='Escape'){replaceMode=false;$('menu').hidden=true;stopPlay();cancelMove();setTool('select');selectItem(null);return}
 if(ctrl&&['KeyN','KeyO','KeyS','KeyZ','KeyY','KeyP'].includes(key)){
  e.preventDefault();return act(({KeyN:'new',KeyO:'open',KeyS:'save',KeyZ:e.shiftKey?'redo':'undo',KeyY:'redo',KeyP:'print'})[key])
 }
 if(key==='F1'){e.preventDefault();return act('help')}
 if(mode!=='edit'){if(key==='ArrowLeft'||key==='ArrowRight'){e.preventDefault();goStep(stepIdx+(key==='ArrowLeft'?-1:1))}return}
 if(ctrl){
  if(['KeyG','KeyA','KeyC','KeyV','KeyD'].includes(key))e.preventDefault();
  if(key==='KeyA'){cancelMove();selection=new Set(visible().map(x=>x.u));return refresh()}
  if(key==='KeyC')copyParts();
  if(key==='KeyV'&&copyBin.length){awaitAssets(copyBin);return}
  if(key==='KeyD')return duplicate();if(key==='KeyG')return act('group');return
 }
 if(rotationKeys[key]&&selection.size){
  e.preventDefault();if(pivotShortcut(key,e.shiftKey))return;const [axis,k]=rotationKeys[key];return rotatePicked(axis,90*k)
 }
 if(moveKeys.includes(key)&&selection.size){
  e.preventDefault();return change(()=>rigid(allSelected(),V(),Q(),keyboardOffset(key,e.shiftKey)),true)
 }
 if(key==='Delete'||key==='Backspace'){e.preventDefault();return removeSelected()}
 if(key==='KeyR')return rotatePicked(prefs.axis,prefs.angle*(e.shiftKey?-1:1));if(key==='KeyF')return frame(visible(),false);
 if(key==='KeyH')return act('hide');if(key==='KeyV')return setTool('select');if(key==='KeyM')return setTool('move');if(key==='KeyC')return setTool('link')
}));
async function awaitAssets(list){try{const owner=project;if(!list.every(a=>assets.has(a.id)))await prepare(list);if(owner===project)duplicate(list)}catch(e){fail(e)}}
document.addEventListener('keyup',e=>{
 if((e.code==='ShiftLeft'||e.code==='ShiftRight')&&drag?.mouse){drag.mouse.shiftKey=false;showDraft()}
});
function uiLanguage(next,save=true){
 if(!next||next===RFText.code)return;
 const moveLabel=value=>{const id=Object.keys(RFStrings).find(k=>!k.startsWith("part.")&&rfT(k)===value);return id||""};
 const focusKey=moveLabel(paperSection),folds=Array.from(openSections,([k,v])=>[moveLabel(k),v]);
 const ok=RFText.set(next,save);
 if(focusKey)paperSection=rfT(focusKey);openSections.clear();for(const [id,v] of folds)if(id)openSections.set(rfT(id),v);
 shelfKey='';pictureCache.clear();
 $('viewname').textContent=$('viewname').dataset.view==='usb'?rfT('ui.usbView'):cameraLabels[$('viewname').dataset.view||'iso'];
 photoButton();$('language').value=RFText.code;
 $('language').title=rfT('app.language');
 $('language').setAttribute('aria-label',rfT('app.language'));
 $('menu').hidden=true;$('toast').textContent='';
 if(playing)stopPlay();
 refresh();
 if(ok===false)notify(rfT('app.storage'));
}
function languagePicker(){
 const picker=$('language');
 picker.innerHTML=RFText.choices();picker.title=rfT('app.language');
 picker.setAttribute('aria-label',picker.title);
 picker.onchange=()=>{uiLanguage(picker.value);picker.blur()};
 window.addEventListener('storage',e=>{
  if(e.key==='rf-language'&&e.newValue){
   const update=()=>uiLanguage(e.newValue,false);
   if($('dialog').open)$('dialog').addEventListener('close',update,{once:true});else update()
  }
 })
}

async function boot(){
 desktopLaunch();languagePicker();photoProbe();
 updateColors();bootView();replaceProject(fresh());await prepare(Object.values(leadTypes).map(id=>({id})))
}
window.addEventListener('beforeunload',event=>{if(dirty||window.RFStudio?.unsaved()){event.preventDefault();event.returnValue=true}});

// Assembly tree and node operations. Node membership is independent of Ctrl+G.
let closedNodes=new Set(),copyPlan=null;
function nodeGroup(a){
 const id=project.steps[a.s]?.nodeId;
 if(id&&id!==editNode)return project.items.filter(b=>project.steps[b.s].nodeId===id);
 return a.g?project.items.filter(b=>b.g===a.g&&project.steps[b.s].nodeId===id):[a]
}
function focusNode(id='',select=false){
 const plan=nodePlan(project),n=plan.nodes.get(id),prev=plan.nodes.get(editNode);
 cancelMove();selection.clear();pendingPort=null;editNode=n&&!select?id:'';
 if(n){
  closedNodes.delete(id);
  stepIdx=select?n.mount:n.first;
  if(select)selection=new Set(project.items.filter(a=>plan.at[a.s]===n).map(a=>a.u))
 }else if(prev)stepIdx=prev.mount;
 refresh();$('tree')?.querySelector('.now')?.scrollIntoView?.({block:'nearest'})
}
function partMenu(a,e,el){
 if(mode!=='edit'||drag||held||!a)return;
 if(!selection.has(a.u))selectItem(a.u,e.ctrlKey||e.shiftKey);
 const id=project.steps[a.s].nodeId;
 const rows=id?[['nodeMenu:'+id,rfT("ui.d6f0f5847")]]:[['makeNode',rfT("ui.74352fce3")]];
 menu(el,[...rows,null,['copyParts',rfT("ui.4a05d8619")],['clone',rfT("ui.c9a3458cb")],['toStep',rfT("ui.e1912e57d")],['hide',rfT("ui.9f774d708")],['del',rfT("ui.86ea33aef")]],e)
}
function nodeMenu(el,id,e){
 const n=nodePlan(project).nodes.get(id);if(!n)return;
 menu(el,[
  ['nodeSelect:'+id,rfT("ui.d594b6dfd")],
  editNode===id?['nodeEnd',rfT("ui.d46d9ff1c")]:['nodeEdit:'+id,rfT("ui.dd008e107")],
  ['nodePages:'+id,rfT("ui.b4baaea3b")],['nodeRename:'+id,rfT("ui.f13ae7ba7")],
  ['nodeMove:'+id,rfT("ui.37a8aa06a")],null,['nodeRelease:'+id,rfT("ui.290174783")]
 ],e)
}
$('right').addEventListener('contextmenu',e=>{
 if(mode!=='edit')return;
 const row=e.target.closest('[data-item]'),folder=e.target.closest('[data-node]');
 if(!row&&!folder)return;
 e.preventDefault();safe(()=>row?partMenu(byUid(row.dataset.item),e,$('right')):nodeMenu($('right'),folder.dataset.node,e))
});
function makeNodeDialog(){
 const items=allSelected(),plan=nodePlan(project);
 if(!items.length||items.some(a=>plan.at[a.s]))return notify(rfT("ui.f1368a8f7"));
 const names=new Set([...plan.nodes.values()].map(n=>n.name));let j=1;while(names.has((rfT("engine.564eba152")+" ")+j))j++;
 const src=new Set(items.map(a=>a.s)),count=src.size>1?src.size:new Set(items.map(stepTileKey)).size;
 const html=("<label>"+rfT("ui.c4e79802b")+"<input id=\"nodeName\" maxlength=\"80\" value=\""+rfT("engine.564eba152")+" ")+j+'"></label>'+
  ("<p>"+rfT("ui.d2fd34be8")+" ")+items.length+(rfT("ui.b541e808f")+" ")+count+'. '+(src.size>1?rfT("ui.9b71ceebd"):rfT("ui.1089e1287"))+(" "+rfT("ui.f6f268119")+"</p>");
 modal(rfT("ui.51ad613ea"),html,rfT("ui.320bf006f"),()=>change(()=>{
  const n=buildNode(project,items,$('nodeName').value.trim()||(rfT("engine.564eba152")+" ")+j);
  editNode='';stepIdx=n.mount;folded.clear();closedNodes.delete(n.id)
 }));$('nodeName').select()
}
function nodeCommand(k,id,el){
 const plan=nodePlan(project),n=plan.nodes.get(id);
 if(k==='makeNode')return makeNodeDialog();
 if(k==='nodeEnd')return focusNode();
 if(!n)return;
 switch(k){
 case 'nodeFold':closedNodes.has(id)?closedNodes.delete(id):closedNodes.add(id);return inspector();
 case 'nodeSelect':return focusNode(id,true);
 case 'nodeEdit':return focusNode(id);
 case 'nodeMenu':return nodeMenu(el,id);
 case 'nodeRename':return ask(rfT("ui.e5819a625"),rfT("ui.3de49828e"),n.name,name=>{
  if(name)change(()=>{for(const t of project.steps)if(t.nodeId===id){delete t.nodeNameKey;t.nodeName=name.slice(0,80)}})
 });
 case 'nodePages':changeMode('page');stepIdx=n.first;paperIndex=pagePlan().findIndex(g=>g.steps.includes(n.first));paperUI();return;
 case 'nodeMove':return menu(el,project.steps.flatMap((t,j)=>t.nodeId?[]:[['mountNode:'+id+':'+j,(rfT("engine.ee899dd5c")+" ")+(j+1)+(j===n.mount?' ✓':'')]]));
 case 'nodeRelease':return change(()=>{
  const members=project.items.filter(a=>plan.at[a.s]===n);
  stepIdx=releaseNode(project,id);editNode='';folded.clear();selection=new Set(members.map(a=>a.u))
 })
 }
}
function moveNodeTo(id,j){
 const n=nodePlan(project).nodes.get(id),target=project.steps[j];
 if(!n||!target||target.nodeId||n.mount===j)return;
 change(()=>{
  const next=project.steps.slice(),batch=next.splice(n.first,n.last-n.first+1);
  next.splice(next.indexOf(target),0,...batch);mapSteps(project,next);
  stepIdx=project.steps.indexOf(target);folded.clear();editNode=''
 })
}
function assignRows(ids,j){
 const chosen=new Set(ids),plan=nodePlan(project),items=project.items.filter(a=>chosen.has(a.u)),target=project.steps[j];
 if(!target||!items.length)return;
 const from=plan.at[items[0].s];
 if(items.some(a=>plan.at[a.s]!==from)||from&&target.nodeId&&from.id!==target.nodeId)
  return notify(rfT("ui.89aee52ba"));
 if(!target.nodeId&&from&&items.every(a=>plan.at[a.s]===from)&&items.length===project.items.filter(a=>plan.at[a.s]===from).length)return moveNodeTo(from.id,j);
 change(()=>{
  for(const a of items)a.s=j;
  stepIdx=j;editNode=target.nodeId||'';folded.delete(j);selection=new Set(ids)
 })
}
function syncNodes(){
 const plan=nodePlan(project);
 const used=new Set(project.items.map(a=>plan.at[a.s]?.id));
 const here=project.steps[stepIdx];
 if([...plan.nodes.keys()].some(id=>!used.has(id))){
  const keep=project.steps.filter(t=>!t.nodeId||used.has(t.nodeId));
  mapSteps(project,keep);stepIdx=Math.max(0,keep.indexOf(here));folded.clear()
 }
 if(editNode&&!used.has(editNode))editNode=''
}
function nodeCopies(rows){
 const plan=nodePlan(project),copies=[];
 for(const n of plan.nodes.values()){
  const items=[];
  rows.forEach((a,i)=>{if(plan.at[a.s]===n)items.push([i,a.s-n.first])});
  if(!items.length||items.length!==project.items.filter(a=>plan.at[a.s]===n).length)continue;
  copies.push({name:(n.name+(" "+rfT("ui.a92d1a1bb"))).slice(0,80),steps:clone(project.steps.slice(n.first,n.last+1)),items})
 }
 const map=wireMap(rows);
 const leads=visibleWires(project,rows);
 if(leads.length)copies.leads=leads.map(w=>({...w,via:w.via.map(v=>v.u?v:localBend(V(v.p),map.get(w.from.u)))}));
 return copies
}
function copyParts(){copyBin=clone(allSelected());copyPlan=nodeCopies(copyBin)}
function insertTreeStep(){
 const i=stepIdx,plan=nodePlan(project),n=plan.at[i];
 change(()=>{
  const next=project.steps.slice(),at=n&&!editNode?n.mount+1:i+1;
  next.splice(at,0,n&&editNode?nodeStep(n):makeStep());mapSteps(project,next);
  stepIdx=at;folded.clear();selection.clear();setTimeout(()=>$('tree')?.querySelector('.now')?.scrollIntoView({block:'nearest'}),0)
 })
}
function deleteTreeStep(){
 const items=project.items,plan=nodePlan(project),n=plan.at[stepIdx],old=project.steps[stepIdx];
 if(n&&n.first===n.last)return notify(rfT("ui.36b26acad"));
 const options=project.steps.filter((t,i)=>t!==old&&plan.at[i]===n);
 if(!options.length)return notify(rfT("ui.e8db6ee0a"));
 const target=options.filter(t=>project.steps.indexOf(t)<stepIdx).at(-1)||options[0];
 modal(rfT("ui.da83baad1"),rfT("ui.6c8a510cc"),rfT("ui.ed557802e"),()=>change(()=>{
  const move=plan.mounts[stepIdx]||[];
  const batch=project.steps.filter((t,k)=>move.includes(plan.at[k]));
  const next=project.steps.filter(t=>t!==old&&!batch.includes(t));
  next.splice(next.indexOf(target),0,...batch);
  const assigned=new Map(items.filter(a=>a.s===stepIdx).map(a=>[a,target]));
  mapSteps(project,next,assigned);stepIdx=next.indexOf(target);folded.clear()
 }))
}
function shiftTreeStep(dir){
 const plan=nodePlan(project),n=plan.at[stepIdx],step=project.steps[stepIdx];
 if(n){
  const next=project.steps.slice(),j=stepIdx+dir;
  if(plan.at[j]!==n)return notify(rfT("ui.4b3ecc939"));
  change(()=>{[next[j],next[stepIdx]]=[step,next[j]];mapSteps(project,next);stepIdx=j;folded.clear()})
 }else{
  const blocks=[];let start=0;
  for(let i=0;i<project.steps.length;i++)if(!plan.at[i]){blocks.push(project.steps.slice(start,i+1));start=i+1}
  const i=blocks.findIndex(b=>b.at(-1)===step),j=i+dir;if(!blocks[j])return;
  change(()=>{[blocks[j],blocks[i]]=[blocks[i],blocks[j]];mapSteps(project,blocks.flat());stepIdx=project.steps.indexOf(step);folded.clear()})
 }
}

window.formaBoot = boot();window.formaBoot.catch(fail)

function splitDialog(){
 const i=stepIdx,items=project.items.filter(a=>a.s===i);
 if(items.length<2)return notify(rfT("ui.99ac57bcf"));
 modal(rfT("ui.7f23a9faa"),("<p>"+rfT("ui.649be2121")+" ")+items.length+(rfT("ui.48aae2036")+"</p><label>"+rfT("ui.9244df26e")+"<input id=\"splitCount\" type=\"number\" min=\"1\" max=\"")+(items.length-1)+'" value="'+Math.min(4,items.length-1)+'"></label>',rfT("ui.6f6d25b8f"),()=>{
  let n=clamp(Math.trunc(+$('splitCount').value)||1,1,items.length-1),count=Math.ceil(items.length/n)-1;
  change(()=>{
   const plan=nodePlan(project),next=project.steps.slice(),nodule=plan.at[i];
   next.splice(i+1,0,...Array.from({length:count},()=>nodule?nodeStep(nodule):makeStep()));
   const assigned=new Map(items.map((a,j)=>[a,next[i+Math.floor(j/n)]]));
   mapSteps(project,next,assigned);folded.clear()
  })
 })
}
function arrowDrag(container,j){
 const arrow=container.querySelector('.arrow');if(!arrow)return;
 arrow.onpointerdown=e=>{
  e.preventDefault();e.stopPropagation();arrow.setPointerCapture(e.pointerId);
  let b=container.getBoundingClientRect(),ax,ay;
  arrow.onpointermove=t=>{ax=round(clamp((t.clientX-b.left)/b.width*100,3,97),1);ay=round(clamp((t.clientY-b.top)/b.height*100,3,97),1);arrow.style.left=ax+'%';arrow.style.top=ay+'%'};
  arrow.onpointerup=()=>{arrow.onpointermove=null;if(ax!=null)change(()=>{stepIdx=j;Object.assign(project.steps[j],{ax,ay})})}
 }
}
$('artUpload').onchange=e=>safe(async()=>{
 let f=e.target.files[0],s=project.steps[stepIdx],pg=mode==="page"?activeSheet:null;if(!f)return;
 if(!['image/png','image/jpeg','image/webp'].includes(f.type)||f.size>1750000)throw Error(rfT("ui.e4ba3c285"));
 let img=await createImageBitmap(f);img.close();
 const photo='data:'+f.type+';base64,'+b64(new Uint8Array(await f.arrayBuffer()));
 if(project.steps.includes(s)&&(!pg||(!paperLocked(pg,project.steps.indexOf(s))&&pg.key===activeSheet?.key)))change(()=>{(pg&&pg.kind!=="s"?pageRecord(pg):s).photo=photo})
});
