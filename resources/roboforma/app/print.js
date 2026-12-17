'use strict';
let paperSection='',activeTile='',paperOrbit=null;
let paperIndex=0,styleTab=false,pageZoom=100,paperPreview=false,chosenLayer='model',activeSheet=null;
const pictureCache=new Map(),openSections=new Map([[rfT("print.540571322"),true],[rfT("print.e917d9ed8"),true]]);
const cameraLabels={get auto(){return rfT("print.343488ae2")},get iso(){return rfT("ui.63581fc3e")},get top(){return rfT("ui.aa6b22c2d")},get front(){return rfT("ui.f9a94d1b5")},get side(){return rfT("ui.600c48eb0")},get left(){return rfT("ui.4af2530fc")},get back(){return rfT("ui.92a951c1f")},get bottom(){return rfT("ui.fa1881309")},get custom(){return rfT("print.bb3de5fb6")}};
const layoutLabels={get '1'(){return rfT("print.9807f2426")},get '2r'(){return rfT("print.5d6c208a6")},get '2c'(){return rfT("print.f089ce901")},get '3r'(){return rfT("print.cb3457d48")},get '3c'(){return rfT("print.4a9d9f51c")},get '4'(){return rfT("print.8f64db912")},get '6r'(){return rfT("print.ade028d42")},get '6c'(){return rfT("print.07a98354c")}};
function sheetSpec(p=project.page){
 let [w,h]=sheetSizes[p.size]||sheetSizes.A4;if(p.land)[w,h]=[h,w];
 return {w,h,margin:p.margin??10,unit:n=>+(100*n/w).toFixed(4)+'cqw'}
}
function globalStyle(p=project.page){return {...printDefaults,parts:p.parts,highlight:p.highlight,cols:p.frame,rows:p.frame,includeScale:p.guide,...p.style}}
function sheetStyle(pg){const s={...globalStyle(),...project.page.sheets?.[pg.key]?.style};return pg.kind==='s'?s:previewFields(pg,stepIdx,s)}
// The open step owns the format. Step content, callouts and displaced parts stay local.
function formatOwner(i,m=project){return m.steps[angleSource(i,m)]}
function stepLayout(pg,i){
 const t=project.steps[i],owner=formatOwner(i);
 const layout=((t.locked||project.page.sheets?.[pg.key]?.locked)&&t.pinnedLayout)||owner;
 return {...t,pos:layout.pos,tileAngles:layout.tileAngles}
}
function pinFormat(pg,i,lock){
 const t=project.steps[i];
 if(!lock){delete t.pinnedPose;delete t.pinnedLayout;return}
 const {pos,tileAngles}=stepLayout(pg,i);
 t.pinnedPose={...stepValues(stepStyle(pg,i)),...freezePose(i)};
 t.pinnedLayout=clone({pos:pos||{},tileAngles:tileAngles||{}})
}
const angleKeys=viewKeys.filter(k=>k!=='zoom');
function angleSource(i,m=project){
 while(i>0&&!m.steps[i]?.ownView)i--;
 return i
}
function pagePose(i,base=globalStyle()){
 const j=angleSource(i),t=project.steps[j],src={...base,...t?.sty};
 return {...Object.fromEntries(angleKeys.map(k=>[k,src[k]])),viewIndex:j}
}
function freezePose(i){
 const s=pagePose(i),a=Object.fromEntries(angleKeys.map(k=>[k,s[k]]));
 if(a.camera==='auto'){
  const [az,el]=viewAngles(s,i);
  Object.assign(a,{camera:'custom',az,el,roll:0})
 }
 return a
}
function setOwnView(i,open){
 const t=project.steps[i];
 if(!i||!!t.ownView===open)return;
 if(open){
  const src=formatOwner(i);
  t.sty={...stepValues(src.sty),...freezePose(i)};
  t.pos=clone(src.pos||{});t.tileAngles=clone(src.tileAngles||{});t.ownView=true
 }else{
  delete t.ownView;
  t.sty={};t.pos={};t.tileAngles={}
 }
}
function angleControl(i){
 const own=angleSource(i)===i;
 return '<div class="pAngle">'+(i?pc('ownView',lockIcon(!own)+(own?rfT("print.ebac305f7"):(rfT("print.6f9be6d9e")+" ")+(angleSource(i)+1)),own,own?rfT("print.e645c30f2"):rfT("print.d281a01c8")):("<small>"+rfT("print.f7781fe5f")+"</small>"))+
 '<small>'+(own?rfT("print.1de4c410b"):rfT("print.6b10c0e67"))+'</small></div>'
}
let livePrint=null;
function previewFields(pg,i,s){
 const p=livePrint;
 if(!p||p.owner!==project||p.key!==pg.key||paperLocked(pg,i))return s;
 if(!p.global&&p.i!==i&&(p.k==='pullMM'||i<p.i||angleSource(i)>p.i))return s;
 if(p.global&&(project.page.sheets?.[pg.key]?.style?.[p.k]!=null||pg.kind==='s'&&formatOwner(i)?.sty?.[p.k]!=null))return s;
 return {...s,[p.k]:p.v}
}
function previewPrint(el){
 if(mode!=='page'||!activeSheet||(!styleTab&&paperLocked()))return;
 const k=el.dataset.change?.slice(6);
 if(!['zoom','partScale','pullMM'].includes(k)||!el.value||!Number.isFinite(+el.value))return;
 const v=clamp(+el.value,+el.min,+el.max);
 for(const other of $('right').querySelectorAll('[data-change="print:'+k+'"]'))if(other!==el)other.value=v;
 const pg=activeSheet;
 const next=livePrint={owner:project,key:pg.key,i:stepIdx,k,v,global:styleTab};
 if(k==='zoom'){
  for(const i of pg.steps){
   const img=$('paper').querySelector('[data-slot="'+i+'"] [data-layer="model"]');
   if(img)img.style.transform='scale('+stepStyle(pg,i).zoom/100+')'
  }
  return
 }
 requestAnimationFrame(()=>{
  if(livePrint!==next||mode!=='page'||activeSheet!==pg)return;
  const wrap=$('paper').querySelector('.pWrap');
  if(wrap)wrap.innerHTML=pageHTML(pg,1)
 })
}
function previewOrbit(d){
 for(const i of d.sheet.steps){
  if(i<d.i||i>d.i&&angleSource(i)>d.i||paperLocked(d.sheet,i))continue;
  const img=i===d.i?d.img:$('paper').querySelector('[data-slot="'+i+'"] [data-layer="model"] img');
  if(!img)continue;
  const fields={...stepStyle(d.sheet,i),...Object.fromEntries(angleKeys.map(k=>[k,d.st[k]])),...orbitFields(d),highlight:false};
  const pic=stageArt(i===d.i?d.items:assemblyItems(project,i),i,fields,Number(img.dataset.aspect)||d.aspect,0,true,true);
  if(pic?.src)img.src=pic.src
 }
}

function stepStyle(pg,i){
 const step=project.steps[i],src=formatOwner(i),pin=step?.locked||project.page.sheets?.[pg.key]?.locked?step?.pinnedPose:null;
 const s=previewFields(pg,i,{...sheetStyle(pg),...stepValues(src?.sty),...pagePose(i),...pin});
 if(!step?.nodeId&&project.steps[i-1]?.nodeId&&src?.sty?.preview==null&&pin?.preview==null)s.preview=true;
 return s
}
function paperLocked(pg=activeSheet,i=stepIdx){
 return paperPreview||!!project.page.sheets?.[pg?.key]?.locked||!!(pg?.kind!=='b'&&project.steps[i]?.locked)
}
function denyPaper(pg=activeSheet,i=stepIdx){
 if(!paperLocked(pg,i))return false;
 notify(paperPreview?rfT("print.470a1798f"):project.page.sheets?.[pg?.key]?.locked?rfT("print.0608144d4"):rfT("print.71cc24744"));return true
}
function pageRecord(pg){return ((project.page.sheets??={})[pg.key]??={style:{}})}
function pagePlan(m=project){
 const p=m.page,pages=[],{w,h,margin}=sheetSpec(p),all=counts(m);
 const nx=clamp(Math.floor((w-margin*2)/43),3,7),ny=clamp(Math.floor((h-margin*2-18)/42),2,8),cap=nx*ny;
 const inventory=(items,kind,i=0)=>{for(let off=0;off<items.length;off+=cap)pages.push({key:kind+(kind==='b'?'':i+'-')+(off/cap),kind,i,nx,ny,start:off,rows:items.slice(off,off+cap),steps:[]})};
 if(p.bom)inventory(all,'b');
 let flow=p.flow||({1:'1',2:'2r',3:'3r',4:'4',6:'6r'})[p.layout]||'1';
 for(let i=0;i<m.steps.length;){
  const key='s'+i,def=p.sheets?.[key],layout=def?.layout||flow;if(def?.follow)flow=layout;
  let [x,y]=layouts[layout],n=Math.min(m.steps.length-i,x*y),steps=Array.from({length:n},(_,k)=>k+i);
  // A reflow above a locked sheet must neither consume its steps nor merge its last row.
  if(def?.locked&&def.span)n=Math.min(n,def.span);
  for(let cut=1;cut<n;cut++)if(p.sheets?.['s'+(i+cut)]?.locked){n=cut;break}
  steps.length=n;
  const max=Math.min(24,Math.max(3,Math.floor((w-2*margin)/x*.29/13))*Math.max(2,Math.floor((h-2*margin)/y/16)));
  pages.push({key,kind:'s',i,x,y,layout,steps,max});
  for(let j of steps)if((((def?.locked||m.steps[j].locked)?m.steps[j].pinnedPose?.parts:null)??formatOwner(j,m)?.sty?.parts??def?.style?.parts??p.style?.parts??p.parts))inventory(counts(m,j).slice(max),'e',j);
  i+=n
 }return pages
}
function pageGo(delta){paperSection=activeTile='';paperIndex=clamp(paperIndex+delta,0,pagePlan().length-1);chosenLayer='model';paperUI();$('sequence').querySelector('.active')?.scrollIntoView({block:'nearest'})}
function cachePicture(key,paint){
 if(!pictureCache.has(key)){
  let url=paint();if(!url)return '';
  if(pictureCache.size>=320)pictureCache.delete(pictureCache.keys().next().value);
  pictureCache.set(key,url)
 }return pictureCache.get(key)
}
function artPiece(r,angles=null,live=false){
 const key='item/'+r.id+'/'+r.c+'/'+(angles||'');
 const draw=()=>{
  if(!assets.has(r.id))return '';
  const a=instance(r.id,r.c);
  if(!angles)return headerArt([a],null,null,276,204,true,cropPicture);
  const [az,el]=angles.map(v=>v*RAD);
  return headerArt([a],null,null,276,204,[Math.sin(az)*Math.cos(el),Math.sin(el),Math.cos(az)*Math.cos(el)],cropPicture)
 };
 return live?draw():cachePicture(key,draw)
}
let pullId='';
const pickPictures=new Map();
const dirList={'+X':[1,0,0],'-X':[-1,0,0],'+Y':[0,1,0],'-Y':[0,-1,0],'+Z':[0,0,1],'-Z':[0,0,-1]};
function pullChoices(i){
 const plan=nodePlan(project),groups=new Map();
 for(const a of assemblyItems(project,i,plan)){
  if(a.s!==i)continue;
  const orig=byUid(a.u),node=plan.at[orig.s],mounted=node&&node.mount===i;
  const key=mounted?node.id:a.u;
  if(!groups.has(key))groups.set(key,{u:a.u,name:mounted?(rfT("print.b5fcb4c43")+" ")+node.name:meta(a.id).name+' №'+(project.items.indexOf(orig)+1),rows:[]});
  groups.get(key).rows.push(a)
 }
 return [...groups.values()]
}
function pullTarget(choice,i,along=null){
 const ids=new Set(choice.rows.map(a=>a.u)),items=assemblyItems(project,i);
 const others=items.filter(a=>!ids.has(a.u)),map=wireMap(others);
 const center=bounds(choice.rows).getCenter(V());
 const candidates=[];
 for(const a of choice.rows)for(const l of project.links){
  const u=l.a===a.u?l.b:l.b===a.u?l.a:'',b=map.get(u);if(!b)continue;
  const hole=port(b,l.a===a.u?l.j:l.i),axis=hole.n.clone();
  const diff=center.clone().sub(bound(b).getCenter(V()));
  if(axis.dot(diff)<0)axis.negate();
  const seat=meta(b.id).ports[l.a===a.u?l.j:l.i];
  const half=Math.min(12,Number(seat.len)||0)/2;
  const align=along?Math.abs(axis.dot(along)):0;
  const point=hole.p.clone();
  if(align>.96)point.addScaledVector(along,half);
  candidates.push({axis,point,rank:along?(align>.96?1e5+point.dot(along):align):(b.s<i?1e4:0)+Math.abs(axis.dot(diff))})
 }
 if(candidates.length)return candidates.sort((a,b)=>b.rank-a.rank)[0];
 const d=others.length?center.clone().sub(bounds(others).getCenter(V())):V([1,0,0]);
 let axis=V([1,0,0]),max=0;
 for(const v of Object.values(dirList)){const n=V(v).dot(d);if(n>max){max=n;axis=V(v)}}
 return {axis,point:center}
}
function moveForDrawing(items,i,st){
 const pulls=project.steps[i].pull||[];
 if(!pulls.length)return {rows:items,arrows:[]};
 const choices=pullChoices(i),motion=new Map(),arrows=[];
 for(const v of pulls){
  const target=choices.find(c=>c.rows.some(a=>a.u===v.u));if(!target)continue;
  const mm=v.u===pullId&&st.pullMM!=null?st.pullMM:v.mm;
  const delta=V(v.dir).normalize().multiplyScalar(mm);
  for(const a of target.rows)motion.set(a.u,delta);
  const axis=delta.clone().normalize(),{point}=pullTarget(target,i,axis);
  const box=bounds(target.rows);
  const front=V(['x','y','z'].map(k=>axis[k]>0?box.min[k]:box.max[k]));
  const gap=clamp(mm+front.sub(point).dot(axis),mm*.44,mm);
  arrows.push({to:point,from:point.clone().addScaledVector(axis,gap)})
 }
 return {rows:items.map(a=>motion.has(a.u)?{...a,p:V(a.p).add(motion.get(a.u)).toArray()}:a),arrows}
}
function pullControls(i){
 const choices=pullChoices(i),t=project.steps[i],all=t.pull||[];
 if(!choices.length)return ("<small>"+rfT("print.b299c5f21")+"</small>");
 const choice=choices.find(c=>c.u===pullId)||choices.find(c=>all.some(v=>c.u===v.u))||choices[0];
 pullId=choice.u;
 const state=all.find(v=>v.u===pullId);
 let h=("<label class=\"pPullSelect\">"+rfT("print.05fbf1053")+"<select data-change=\"print:pullItem\">")+opts(choices.map(c=>[c.u,c.name]),pullId)+'</select></label>';
 if(!state)return h+pc('pull/'+choice.u,rfT("print.a438cfc1c"));
 const dir=Object.keys(dirList).find(k=>V(dirList[k]).distanceTo(V(state.dir))<.001)||'axis';
 const atr=' min="1" max="200" step="1" data-change="print:pullMM" value="'+state.mm+'"';
 h+=("<div class=\"pField pRange\"><span>"+rfT("print.f11b3f8f4")+"</span><input aria-label=\""+rfT("print.022ce481d")+"\" type=\"range\"")+atr+("><input aria-label=\""+rfT("print.40365f8bd")+"\" type=\"number\"")+atr+'></div>';
 h+=pickField('pullDir',rfT("print.7af7cb1da"),{axis:rfT("print.873012f56"),...Object.fromEntries(Object.keys(dirList).map(k=>[k,k]))},dir);
 h+='<div class="pActions">'+pc('pullFlip',rfT("print.a34ed7a7a"))+pc('pullBack/'+pullId,rfT("print.422db65a1"))+'</div>';
 return h
}
function pullApply(a,v){
 const i=stepIdx,t=project.steps[i],id=a==='pull'||a==='pullBack'||a==='pullEdit'?v:pullId;
 const choice=pullChoices(i).find(c=>c.u===id);if(!choice||denyPaper())return;
 const prev=t.pull?.find(p=>p.u===id);
 pullId=id;styleTab=false;paperSection=rfT("print.20a02960d");chosenLayer='model';activeTile='';
 if(a==='pullEdit'||a==='pull'&&prev)return panelOnly(true);
 if(a!=='pull'&&!prev)return;
 paperModify(()=>{
  if(a==='pull') (t.pull??=[]).push({u:id,dir:pretty(pullTarget(choice,i).axis.toArray()),mm:26});
  if(a==='pullFlip')prev.dir=prev.dir.map(x=>-x);
  if(a==='pullDir')prev.dir=dirList[v]||pretty(pullTarget(choice,i).axis.toArray());
  if(a==='pullMM')prev.mm=clamp(Math.round(+v)||1,1,200);
  if(a==='pullBack'){t.pull=t.pull.filter(p=>p.u!==id);if(!t.pull.length)delete t.pull;paperSection=''}
 })
}
function hitDrawing(d){
 const pic=pickPictures.get(d.i),pick=pic?.pick;
 if(!pick)return null;
 const r=d.img.getBoundingClientRect(),width=Math.min(r.width,r.height*pic.aspect),height=width/pic.aspect;
 const x=(d.x-r.left-(r.width-width)/2)/width,y=(d.y-r.top-(r.height-height)/2)/height;
 if(x<0||x>1||y<0||y>1)return null;
 const ndc=new T.Vector2(2*((pic.x0||0)+x*pic.fw)-1,1-2*((pic.y0||0)+y*pic.fh));
 const ray=new T.Raycaster(),g=new T.Group();
 g.quaternion.copy(pick.q);
 const {rows}=moveForDrawing(d.items,d.i,d.st);
 for(const a of rows)g.add(partObject(a,false,false,rows));
 g.updateMatrixWorld(true);ray.setFromCamera(ndc,pick.cam);
 let o=ray.intersectObjects(g.children,true)[0]?.object;
 while(o&&!o.userData.uid)o=o.parent;
 freeParts(g);return o?.userData.uid
}
function pullMenu(d){
 panelOnly();
 if(d.sheet.kind!=='s'||paperLocked())return;
 let choices=pullChoices(d.i);
 if(!choices.length)return;
 if(d.tile){
  choices=choices.filter(c=>c.rows.some(o=>stepTileKey(o)===d.tile.key));
  if(!choices.length)return
 }else{
  const hit=hitDrawing(d);
  const one=choices.find(c=>c.rows.some(a=>a.u===hit));
  if(one)choices=[one];
  else if(hit)return notify(rfT("print.9768882ee"))
 }
 const rows=[];
 for(const c of choices.slice(0,12)){
  const prev=project.steps[d.i].pull?.some(v=>v.u===c.u);
  rows.push(['print:'+(prev?'pullEdit/':'pull/')+c.u,(prev?rfT("print.633b4d65f"):rfT("print.a438cfc1c"))+' · '+c.name]);
  if(prev)rows.push(['print:pullBack/'+c.u,(rfT("print.2405f6027")+" ")+c.name])
 }
 if(choices.length>12)rows.push(['print:pullEdit/'+choices[0].u,rfT("print.d9c717e73")]);
 menu(d.host,rows,{clientX:d.x,clientY:d.y})
}
function drawCallouts(ctx,cam,g,w,h,arrows,cables,map){
 if(!arrows.length&&!cables.length)return;
 const scale=Math.max(w,h)/850;
 function projectPoint(p){
  const q=p.clone().applyMatrix4(g.matrixWorld).project(cam);
  return [(q.x+1)*w/2,(1-q.y)*h/2]
 }
 function stroke(pts,color,width){
  ctx.beginPath();for(const [i,p] of pts.entries())i?ctx.lineTo(...p):ctx.moveTo(...p);
  ctx.strokeStyle=color;ctx.lineWidth=width;ctx.stroke()
 }
 ctx.save();ctx.lineJoin='round';ctx.lineCap='round';
 for(const [j,wire] of cables.entries()){
  const line=leadShape(wire,map).line.map(projectPoint),accent=pathInk(j);
  stroke(line,'rgba(255,255,255,.92)',7*scale);stroke(line,accent,4.2*scale);
  const ends=[wire.from,...wire.via,wire.to];
  for(const [k,v] of ends.entries()){
   const p=projectPoint(wirePoint(v,map)),size=scale*(k&&k<ends.length-1?6.5:9);
   ctx.beginPath();ctx.arc(...p,size,0,2*Math.PI);ctx.fillStyle=accent;ctx.fill();ctx.lineWidth=2.2*scale;ctx.strokeStyle='white';ctx.stroke()
  }
 }
 for(const v of arrows){
  const to=projectPoint(v.to),from=projectPoint(v.from);
  const dx=to[0]-from[0],dy=to[1]-from[1],length=Math.hypot(dx,dy),angle=Math.atan2(dy,dx);
  const unit=Math.min(scale,length/28);
  if(length<3*scale){
   for(const [r,c] of [[11,'#ffffff'],[8,'#103a66'],[4,'#ffffff']]){
    ctx.beginPath();ctx.arc(...to,r*scale,0,Math.PI*2);ctx.fillStyle=c;ctx.fill()
   }
   continue
  }
  ctx.save();ctx.translate(...to);ctx.rotate(angle);
  const tail=Math.max(22*unit,length-4*unit);
  ctx.beginPath();ctx.moveTo(0,0);
  for(const [x,y] of [[-22,-11],[-18,-3.6],[-tail/unit,-3.6],[-tail/unit,3.6],[-18,3.6],[-22,11]])ctx.lineTo(x*unit,y*unit);
  ctx.closePath();ctx.strokeStyle='#ffffff';ctx.lineWidth=4*unit;ctx.stroke();ctx.fillStyle='#103a66';ctx.fill();ctx.restore()
 }
 ctx.restore()
}
const pathInk=j=>['#0479b8','#bf500e','#036949','#712e9d','#ac245c','#4852c9'][j%6];

function stageArt(items,i,st,aspect,quality=1,live=false,main=false){
 if(!items.length||items.some(a=>!assets.has(a.id)))return '';
 const v=st.camera==='auto'?project.steps[st.viewIndex??i]?.view:null;
 const w=Math.ceil((quality===2?1760:quality===0?300:930)*Math.min(1,aspect)),h=Math.ceil(w/aspect);
 const drawn=main?moveForDrawing(items,i,st):{rows:items,arrows:[]},rows=drawn.rows;
 const wires=visibleWires(project,rows,i),map=wireMap(rows);
 const key=JSON.stringify([main,wires,drawn.arrows,i,w,h,st.rx,st.ry,st.rz,st.camera,st.az,st.el,st.roll,st.highlight,st.glow,st.thick,v,rows.map(a=>[a.u,a.id,a.p,a.q,a.c,a.s,a.spin,a.spinB,a.belt])]);
 const draw=()=>{
  const s=new T.Scene(),g=new T.Group(),cam=new T.PerspectiveCamera(26,w/h,.05,48000);
  lighting(s);s.add(g);
  for(const a of rows){
   const o=partObject(a,false,false,rows);o.userData.fresh=a.s===i;g.add(o)
  }
  for(const w of wires)g.add(wireBody(w,map))
  g.rotation.set(st.rx*RAD,st.ry*RAD,st.rz*RAD,'XYZ');g.updateMatrixWorld(true);
  const box=new T.Box3().setFromObject(g);
  for(const a of drawn.arrows)for(const p of [a.from,a.to])box.expandByPoint(p.clone().applyMatrix4(g.matrixWorld));
  const dir=v?V(v.p).sub(V(v.t)):st.camera==='custom'?V([Math.sin(st.az*RAD)*Math.cos(st.el*RAD),Math.sin(st.el*RAD),Math.cos(st.az*RAD)*Math.cos(st.el*RAD)]):V(presets[st.camera]||presets.iso);
  if(st.camera==='custom')cam.up.applyAxisAngle(dir.clone().normalize(),st.roll*RAD);
  fitCamera(cam,box,dir,drawn.arrows.length||wires.length?1.12:1.055);
  cam.near=clamp(cam.position.distanceTo(box.getCenter(V()))*.035,.05,80);cam.updateProjectionMatrix();
  const out=document.createElement('canvas'),ctx=out.getContext('2d',{willReadFrequently:true});out.width=w;out.height=h;
  const render=()=>{thumbRenderer.setSize(w,h,false);thumbRenderer.render(s,cam);ctx.clearRect(0,0,w,h);ctx.drawImage(thumbRenderer.domElement,0,0)};
  render();
  if(st.highlight&&g.children.some(o=>o.userData.fresh)){
   const rgba=ctx.getImageData(0,0,w,h);
   const ink=new T.MeshBasicMaterial({color:0xff0000,side:T.DoubleSide}),dark=new T.MeshBasicMaterial({color:0,side:T.DoubleSide});
   const saved=[];for(let o of g.children)for(let child of o.children){saved.push([child,child.material]);child.material=o.userData.fresh?ink:dark}
   try{
    render();const mask=ctx.getImageData(0,0,w,h)?.data;
    if(rgba&&mask){
     const pixels=rgba.data,c=parseInt(st.glow.slice(1),16),r=Math.max(1,Math.round(st.thick*Math.max(w,h)/850));
     for(let y=1;y<h-1;y++)for(let x=1;x<w-1;x++){
      const n=(y*w+x)*4;
      if(mask[n]<60||mask[n-4]>=60&&mask[n+4]>=60&&mask[n-w*4]>=60&&mask[n+w*4]>=60)continue;
      for(let dy=-r+1;dy<=r;dy++)for(let dx=-r+1;dx<=r;dx++){
       if(x+dx<0||x+dx>=w||y+dy<0||y+dy>=h||dx*dx+dy*dy>r*r)continue;
       const q=n+4*(dx+w*dy);pixels[q]=c>>16;pixels[q+1]=c>>8&255;pixels[q+2]=c&255;pixels[q+3]=255
      }
     }ctx.putImageData(rgba,0,0)
    }
   }finally{for(let [child,m]of saved)child.material=m;ink.dispose();dark.dispose()}
  }
  drawCallouts(ctx,cam,g,w,h,drawn.arrows,main?wires.filter(o=>o.s===i):[],map);
  const picture=cropPicture(out,ctx);
  if(main&&quality===1)picture.pick={q:g.quaternion.clone(),cam};
  freeParts(g);return picture
 };
 const result=live||st.pullMM!=null?draw():cachePicture(key,draw);
 if(main&&quality===1&&!live)pickPictures.set(i,result);
 return result
}
const prop=(s,k,u)=>'padding:'+['Top','Right','Bottom','Left'].map(z=>u(s[k+z])).join(' ')+';';
function lettering(s,k,u){return 'font-family:'+s[k+'Font']+',sans-serif;font-size:'+u(s[k+'Size'])+';font-weight:'+(s[k+'Bold']?700:400)+';color:'+s[k+'Color']+';line-height:1.07;'}
function paperBox(s,k,u){return 'background:'+(s[k+'Fill']?s[k+'Bg']:'transparent')+';border:'+(s[k+'Border']?u(s[k+'Width'])+' solid '+s[k+'Ink']:'none')+';border-radius:'+u(s[k+'Radius'])+';gap:'+u(s[k+'Y'])+' '+u(s[k+'X'])+';'+prop(s,k,u)}
// Use rendered pixels rather than the virtual camera frame for snapping and picking.
function cropPicture(source,existing){
 const W=source.width,H=source.height;
 let ctx=existing;
 if(!ctx){
  const copy=document.createElement('canvas');copy.width=W;copy.height=H;
  ctx=copy.getContext('2d',{willReadFrequently:true});ctx.drawImage(source,0,0)
 }
 const pixels=ctx.getImageData(0,0,W,H)?.data||source.data;
 const full=()=>({src:source.toDataURL('image/png'),aspect:W/H,fw:1,fh:1});
 if(!pixels)return full();
 let minX=W,minY=H,maxX=-1,maxY=-1;
 for(let y=0;y<H;y++){
  let left=y*W*4+3,right=left+(W-1)*4;
  const start=left;
  while(left<=right&&pixels[left]<4)left+=4;
  if(left>right)continue;
  while(right>left&&pixels[right]<4)right-=4;
  minX=Math.min(minX,(left-start)/4);maxX=Math.max(maxX,(right-start)/4);
  if(minY>y)minY=y;maxY=y
 }
 if(maxX<minX)return full();
 const pad=Math.max(1,Math.round(Math.max(maxX-minX,maxY-minY)*.008));
 const x=Math.max(0,minX-pad),y=Math.max(0,minY-pad);
 const w=Math.min(W,maxX+pad+1)-x,h=Math.min(H,maxY+pad+1)-y;
 if(w===W&&h===H)return full();
 const out=document.createElement('canvas');out.width=w;out.height=h;
 out.getContext('2d').drawImage(source,x,y,w,h,0,0,w,h);
 return {src:out.toDataURL('image/png'),aspect:w/h,fw:w/W,fh:h/H,x0:x/W,y0:y/H}
}
function partsLayout(rows,t,s,sw,sh,w){
 if(!rows.length)return null;
 const images=rows.map(r=>artPiece(r,t.tileAngles?.[stepTileKey(r)]));
 const edge=s.partsBorder?2*s.partsWidth:0,gap=w*.0022;
 const padX=edge+s.partsLeft+s.partsRight,padY=edge+s.partsTop+s.partsBottom;
 const side=['слева','справа'].includes(s.countPlace);
 const maxW=Math.max(8,sw*.39-padX),maxH=Math.max(8,sh*.96-padY);
 const size=clamp(Math.min(sw,sh)*.24,16,27)*s.partScale/100;
 const options=[];
 for(let cols=1;cols<=Math.min(4,rows.length);cols++){
  const lines=Math.ceil(rows.length/cols);
  function trial(scale){
   const cw=Array(cols).fill(0),rh=Array(lines).fill(0);
   const pics=images.map((img,i)=>{
    const ratio=img.aspect||1.35;
    const iw=size*scale*Math.min(1,ratio),ih=size*scale*Math.min(1,1/ratio);
    const tw=s.countSize*(String(rows[i].n).length*.65+.88)+Math.abs(s.countX)*2;
    const th=s.countSize*1.1+Math.abs(s.countY)*2;
    const col=i%cols,row=Math.floor(i/cols);
    cw[col]=Math.max(cw[col],side?iw+gap+tw:Math.max(iw,tw));
    rh[row]=Math.max(rh[row],side?Math.max(ih,th):ih+gap+th);
    return {w:iw,h:ih,src:img.src||''}
   });
   const width=cw.reduce((a,b)=>a+b,0)+(cols-1)*s.partsX,height=rh.reduce((a,b)=>a+b,0)+(lines-1)*s.partsY;
   return {cw,rh,pics,width,height,scale,fit:width<=maxW&&height<=maxH}
  }
  let out=trial(1);
  if(!out.fit){
   let lo=0,hi=1;
   for(let j=0;j<12;j++){const mid=(lo+hi)/2;if(trial(mid).fit)lo=mid;else hi=mid}
   out=trial(Math.max(.02,lo))
  }
  options.push(out)
 }
 options.sort((a,b)=>b.scale-a.scale||Math.max(a.width/maxW,a.height/maxH)-Math.max(b.width/maxW,b.height/maxH)||a.width-b.width);
 const best=options[0];
 return {...best,w:best.width+padX,h:best.height+padY}
}
function listPics(rows,s,u,owner=null,pack=null){
 return rows.map((r,j)=>{
  const tile=pack?.pics[j],name=meta(r.id).name;
  const pic=tile||artPiece(r,owner?.tileAngles?.[stepTileKey(r)]);
  const style=tile?'flex:none;width:'+u(pic.w)+';height:'+u(pic.h):'transform:scale('+s.partScale/100+')';
  const position=({'низ':'column','верх':'column-reverse','слева':'row-reverse','справа':'row'})[s.countPlace];
  return '<div class="paperPart" data-piece="'+esc(stepTileKey(r))+'" title="'+esc(name+' · '+paintLabel(meta(r.id),r.c))+'" style="flex-direction:'+position+'"><img alt="'+esc(name)+'" draggable="false" style="'+style+'" src="'+(pic.src||'')+'"><span style="'+lettering(s,'count',u)+'position:relative;left:'+u(s.countX)+';top:'+u(s.countY)+'">'+r.n+'×</span></div>'
 }).join('')
}

function measureGuide(t,items,s,u){
 let a=items.find(a=>a.id===t.ruler)||items.find(a=>meta(a.id).measure)||items[0];
 if(!a)return '';
 const d=meta(a.id),len=Math.max(...d.hi.map((v,k)=>v-d.lo[k])),L=Math.round(len*10)/10;
 return '<div class="measure" style="'+paperBox(s,'size',u)+lettering(s,'size',u)+'"><b style="width:'+u(L)+';height:'+u(3)+';border-width:'+u(.35)+'"></b>'+(s.lengthLabel?esc(d.name)+' · '+L+(" "+rfT("engine.b8d125b76")):'')+'</div>'
}
function slotHTML(pg,i,q,plan=nodePlan(project)){
 const node=plan.at[i],mounted=plan.mounts[i]||[];
 const t=stepLayout(pg,i),s=stepStyle(pg,i),{unit:u,w,h,margin}=sheetSpec(),items=assemblyItems(project,i,plan),fresh=items.filter(a=>a.s===i);
 const parts=s.parts?counts(project,i):[],r=parts.slice(0,pg.max);
 const border=s.frame?2*s.weight:0;
 const sw=(w-border-2*margin-s.gx*(pg.x-1))/pg.x,sh=(h-border-2*margin-s.gy*(pg.y-1)-(s.includeScale?5:0))/pg.y;
 const pack=partsLayout(r,t,s,sw,sh,w);
 const right=pack?Math.min(49,pack.w/sw*100+2):0,left=node||((s.preview||s.callout)&&fresh.length)?24:s.number?Math.min(26,(s.numSize*.64*String(i+1).length+4)*100/sw):0;
 let html='';
 function layer(k,content,css='',cls=''){
  let [x,y]=t.pos?.[k]||[0,0],sel=q===1&&!paperLocked(pg,i)&&stepIdx===i&&chosenLayer===k;
  html+='<div data-layer="'+k+'" class="pLayer '+cls+(sel?' pSelected':'')+'" style="--dx:'+(x*sw/w)+';--dy:'+(y*sh/w)+';'+css+'">'+content+'</div>'
 }
 const leads=visibleWires(project,items,i).filter(o=>o.s===i),wireFont=Math.min(clamp(sw*.026,2.1,3.8),sh*.25/Math.max(1,leads.length)/1.4);
 const foot=leads.length?leads.length*wireFont*1.4+1.6:0;
 const aw=sw*Math.max(20,98-right-left)/100,ah=sh*.96-foot,ar=clamp(aw/ah,.25,4);
 if(items.length){
  const pic=stageArt(items,i,s,ar,q,false,true);
  if(pic){
   // Fit the visible assembly between the side panels or below short headings.
   // Keep the result independent of preview resolution and of the user's offsets.
   const headerLeft=(node?Math.max(14,s.numSize+16):s.number?s.numSize+s.numTop+s.numBottom+3:0);
   const headerRight=pack?pack.h+sh*.015+2:0;
   const zones=[[sw*(left+1)/100,sh*.02,aw,ah]];
   const sidePreview=(s.preview||s.callout)&&fresh.length;
   if(pack)zones.push([sw*(left+1)/100,headerRight,sw*(.98-left/100),sh*.98-foot-headerRight]);
   if(!sidePreview){
    zones.push([sw*.01,headerLeft,sw*(.98-right/100),sh*.98-foot-headerLeft]);
    const both=Math.max(headerLeft,headerRight);
    zones.push([sw*.01,both,sw*.98,sh*.98-foot-both])
   }
   const score=zone=>Math.min(zone[2],zone[3]*pic.aspect);
   const zone=zones.reduce((best,row)=>score(row)>score(best)*1.09?row:best);
   const pw=score(zone)*.86,ph=pw/pic.aspect;
   const x=zone[0]+(zone[2]-pw)/2,y=zone[1]+(zone[3]-ph)/2;
   layer('model','<img data-aspect="'+ar+'" draggable="false" alt="" src="'+pic.src+'">','left:'+u(x)+';width:'+u(pw)+';height:'+u(ph)+';top:'+u(y)+';transform:scale('+s.zoom/100+');')
  }
 }
 if(s.number||node){
  const title=node?'<span class="pNodeTag" style="max-width:'+u(sw*.226)+';font-size:'+u(clamp(sw*.033,2.4,4))+'">'+esc(node.name)+'<b>'+(i-node.first+1)+' / '+(node.last-node.first+1)+'</b></span>':'';
  const ns={...s,numSize:Math.min(s.numSize,sh*.26,sw*(node ? .24 : .42)/Math.max(1,String(i+1).length*.65))};
  layer('number',(s.number?String(i+1):'')+title,'left:0;top:0;'+prop(s,'num',u)+lettering(ns,'num',u))
 }
 if(pack)layer('parts',listPics(r,s,u,t,pack)+(parts.length>r.length?'<span class="pMore">+'+(parts.length-r.length)+'</span>':''),
  'top:1.5%;right:1%;width:'+u(pack.w)+';height:'+u(pack.h)+';grid-template-columns:'+pack.cw.map(u).join(' ')+';grid-template-rows:'+pack.rh.map(u).join(' ')+';'+paperBox(s,'parts',u),'pGrid');
 if((s.preview||s.callout)&&mounted.length){
  const k=s.callout?'call':'unit',subStyle={...s,highlight:false,camera:'iso',rx:0,ry:0,rz:0};
  let cardHeight=0;
  const cards=mounted.map(n=>{
   const pieces=project.items.filter(a=>plan.at[a.s]===n);
   const picture=stageArt(pieces,i,subStyle,1.15,q===2?1:0),img=picture.src||'';
   const label=Math.min(s[k+'Size'],clamp(sw*.03,2,4.2));
   const width=sw*.22-s[k+'Left']-s[k+'Right'];
   cardHeight+=Math.min(width*1.25,width/(picture.aspect||1))+w*.0025+label*(n.name.length*label*.55>width?2.25:1.15);
   return '<div class="pNodeCard"><img alt="'+esc(n.name)+'" draggable="false" src="'+img+'"><span style="'+lettering({...s,[k+'Size']:Math.min(s[k+'Size'],clamp(sw*.03,2,4.2))},k,u)+'">'+esc(n.name)+'</span></div>'
  });
  const arrow=s.callout&&s.arrowType!=='нет'?'<b style="position:absolute;left:100%;top:44%;font-size:'+u(7)+';color:'+s.arrowColor+'">'+s.arrowType+'</b>':'';
  layer('unit',cards.join('')+arrow,'left:1%;top:'+clamp((s.number?s.numSize+4:2)/sh*100,4,33)+'%;width:22%;height:'+Math.min(61,100*(cardHeight+s[k+'Top']+s[k+'Bottom']+s[k+'Y']*(cards.length-1)+2*s[k+'Width'])/sh)+'%;display:grid;grid-template-rows:repeat('+cards.length+',minmax(0,1fr));'+paperBox(s,k,u),'pUnit pInstalled')
 }else if((s.preview||s.callout)&&fresh.length){
  const k=s.callout?'call':'unit',sub=fresh;
  layer('unit','<img alt="" draggable="false" src="'+stageArt(sub,i,{...s,highlight:false,camera:'iso'},1.3,q===2?1:0).src+'">'+(s.callout||s.multiplier?'<span style="'+lettering(s,k,u)+(s.callout&&s.separator?'border-top:'+u(.3)+' solid '+s.callInk+';':'')+'">'+(s.callout?(i+1):s.quantity+'×')+'</span>':'')+(s.callout&&s.arrowType!=='нет'?'<b style="position:absolute;left:100%;top:32%;color:'+s.arrowColor+';font-size:'+u(7+s.arrowWidth*2)+';-webkit-text-stroke:'+u(s.arrowWidth*.18)+'">'+s.arrowType+'</b>':''),'left:1%;bottom:3%;width:21%;height:'+Math.min(63,sw/sh*22+13)+'%;display:flex;flex-direction:column;'+paperBox(s,k,u),'pUnit')
 }
 if(leads.length){
  const map=wireMap(items);
  html+='<div class="pLeads" style="font-size:'+u(wireFont)+'">'+leads.map((o,j)=>{
   const label=leadTitle(o,map,project.kit),r=Math.min(1,sw*.94/(wireFont*(label.length*.55+2)));
   return '<div style="font-size:'+r+'em"><i style="background:'+pathInk(j)+'"></i>'+esc(label)+'</div>'
  }).join('')+'</div>'
 }
 if(t.arrow)layer('arrow',esc(t.arrow),'left:50%;top:50%;transform:translate(-50%,-50%);color:'+s.arrowColor+';font-size:'+u(14)+';-webkit-text-stroke:'+u(s.arrowWidth*.25));
 if(t.extras?.flip)layer('flip','↻','left:34%;top:2%;font-family:Arial;font-size:'+u(13)+';color:'+s.arrowColor);
 if(t.extras?.size)layer('size',measureGuide(t,fresh.length?fresh:items,s,u),'bottom:3%;left:8%');
 if(t.extras?.colors){
  const colors=new Map();for(let a of project.items){const d=meta(a.id),c=paint(d,a.c);if(c)colors.set(c,paintLabel(d,a.c))}
  layer('colors',Array.from(colors,([hex,n])=>'<span><i style="background:#'+hex+';width:'+u(5)+';height:'+u(5)+'"></i>'+(s.colorNames?esc(n):'')+'</span>').join(''),'left:3%;bottom:4%;max-width:94%;display:flex;flex-wrap:wrap;'+lettering(s,'colors',u)+paperBox(s,'colors',u),'pColors')
 }
 if(t.extras?.stock){const rows=counts(project);layer('stock',listPics(rows,s,u,t),'left:17%;top:18%;width:65%;height:65%;grid-template-columns:repeat('+Math.max(1,Math.ceil(Math.sqrt(rows.length*sw/sh)))+',minmax(0,1fr));grid-auto-rows:minmax(0,1fr);'+paperBox(s,'parts',u),'pGrid')}
 return '<div class="pSlot" data-slot="'+i+'"'+(t.locked?' data-locked="true"':'')+'>'+html+'</div>'
}
function pageNotes(pg,q){
 const {w,h,unit:u}=sheetSpec(),style=sheetStyle(pg),b=style.frame?2*style.weight:0;
 return (pg.kind==='s'?pg.steps:[pg.i]).map((i,n)=>{
  const t=pg.kind==='s'?stepLayout(pg,i):project.page.sheets?.[pg.key];
  if(!t?.freeText&&!t?.photo)return '';
  const row=pg.kind==='s'?Math.floor(n/pg.x):0,col=pg.kind==='s'?n%pg.x:0,x=pg.x||1,y=pg.y||1;
  const layer=(k,content,css)=>{
   const [dx,dy]=t.pos?.[k]||[0,0],selected=q===1&&!paperLocked(pg,i)&&stepIdx===i&&chosenLayer===k;
   return '<div class="pLayer'+(selected?' pSelected':'')+'" data-layer="'+k+'" style="--dx:'+(dx*(w-b)/w)+';--dy:'+(dy*(h-b)/w)+';'+css+'">'+content+'</div>'
  };
  return '<div class="pFree" data-slot="'+i+'"'+(t.locked?' data-locked="true"':'')+'>'+
   (t.freeText?layer('text',esc(t.freeText),'left:'+((col+.12)/x*100)+'%;top:'+((row+.8)/y*100)+'%;max-width:76%;white-space:pre-wrap;overflow-wrap:anywhere;'+lettering(pg.kind==='s'?stepStyle(pg,i):sheetStyle(pg),'note',u)):'')+
   (t.photo?layer('photo','<img draggable="false" alt="" src="'+t.photo+'">','left:'+((col+.15)/x*100)+'%;top:'+((row+.3)/y*100)+'%;width:'+(27/x)+'%;height:'+(30/y)+'%'):'')+'</div>'
 }).join('')
}
function pageHTML(pg,q=1){
 const s=sheetStyle(pg),{w,h,margin,unit:u}=sheetSpec(),m=margin;let content='';
 if(pg.kind!=='s'){
  const title=pg.kind==='b'?rfT("engine.3551a28a7"):(rfT("engine.ee899dd5c")+" ")+(pg.i+1)+(" "+rfT("print.7442a7105"));
  content='<div class="pInventory"><div style="font:700 '+u(6)+' Arial;margin-bottom:'+u(4)+'">'+title+(pg.start?(" "+rfT("print.1cd010530")):'')+'</div><div class="pGrid" style="flex:1;min-height:0;grid-template-columns:repeat('+pg.nx+',minmax(0,1fr));grid-template-rows:repeat('+pg.ny+',minmax(0,1fr));gap:'+u(s.partsY)+' '+u(s.partsX)+'">'+listPics(pg.rows,s,u,pg.kind==='b'?project.page:stepLayout(pg,pg.i))+'</div></div>'
 }else{
  const plan=nodePlan(project);
  content='<div class="pSlots" style="grid-template-columns:repeat('+pg.x+',minmax(0,1fr));grid-template-rows:repeat('+pg.y+',minmax(0,1fr));gap:'+u(s.gy)+' '+u(s.gx)+'">'+pg.steps.map(i=>slotHTML(pg,i,q,plan)).join('');
  for(let i=1;s.cols&&i<pg.x;i++)content+='<i style="left:calc('+(i/pg.x*100)+'% + '+u(s.gx*(i/pg.x-.5))+');height:100%;width:'+u(s.ruleWidth)+';background:'+s.rule+';transform:translateX(-50%)"></i>';
  for(let i=1;s.rows&&i<pg.y;i++)content+='<i style="top:calc('+(i/pg.y*100)+'% + '+u(s.gy*(i/pg.y-.5))+');width:100%;height:'+u(s.ruleWidth)+';background:'+s.rule+';transform:translateY(-50%)"></i>';
  content+='</div>'
 }
 const scale=s.includeScale?'<span class="pScale" style="width:'+u(50)+';height:'+u(4)+';left:'+u(m+2)+';bottom:'+u(Math.max(1,m/2))+';border-width:'+u(.26)+';font-size:'+u(3)+("\">"+rfT("print.149e66190")+"</span>"):'';
 return '<div class="paperRoot" style="aspect-ratio:'+w+'/'+h+'"><div class="paperFace" style="background:'+(s.fill?s.paper:'white')+';border:'+(s.frame?u(s.weight)+' solid '+s.line:'none')+';border-radius:'+u(s.radius)+';padding:'+u(m)+' '+u(m)+' '+u(m+(s.includeScale?5:0))+'">'+content+scale+pageNotes(pg,q)+'</div></div>'
}
const pc=(id,name,active=false,hint='')=>btn('print:'+id,name,'pBtn'+(active?' active':''),hint);
const field=(id,label,html)=>'<label class="pField"><span>'+esc(label)+'</span>'+html.replace('#FIELD#','data-change="print:'+id+'" aria-label="'+esc(label)+'"')+'</label>';
const pickField=(k,label,options,x)=>field(k,label,'<select #FIELD#>'+opts(Object.entries(options),x)+'</select>');
const toggleField=(k,n,x)=>field(k,n,'<input type="checkbox" #FIELD# '+(x?'checked':'')+'>');
function numField(k,n,x,range=[0,24],step=.1){return field(k,n,'<input type="number" #FIELD# step="'+step+'" min="'+range[0]+'" max="'+range[1]+'" value="'+x+'">')}
const paperGroup=(t,c)=>'<details data-fold="'+esc(t)+'" '+(openSections.get(t)?'open':'')+'><summary>'+esc(t)+'</summary>'+c+'</details>';
function savedStyles(){try{const a=JSON.parse(localStorage.getItem('rf-paper-styles'));if(Array.isArray(a))return a.filter(x=>typeof x.name==='string'&&x.name!=='Стандартный').map(v=>({name:v.name,style:cleanPaperStyle(v.style)}))}catch{}return []}
function lockIcon(locked){
 return '<svg class="ic" aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><rect x="5" y="10" width="14" height="11" rx="2"/><path d="'+(locked?'M8 10V7a4 4 0 0 1 8 0v3':'M8 10V7a4 4 0 0 1 8 0')+'M12 14v3"/></svg>'
}
function selectedTile(pg){
 if(!pg||!activeTile)return null;
 const r=(pg.kind==='s'?counts(project,chosenLayer==='stock'?-1:stepIdx):pg.rows).find(r=>stepTileKey(r)===activeTile);
 return r?{r,owner:pg.kind==='b'?project.page:project.steps[stepIdx],key:activeTile}:null
}
function panelOnly(top=false){
 const el=$('right'),pg=activeSheet;if(!pg||mode!=='page')return;
 const prev=el.scrollTop;
 el.innerHTML=printPanel(pg);
 el.querySelectorAll('details[data-fold]').forEach(x=>x.ontoggle=()=>openSections.set(x.dataset.fold,x.open));
 el.scrollTop=top?0:prev;
 const layout=$('paperTools').querySelector('[data-act="print:layout"]');if(layout)layout.disabled=paperPreview||!!project.page.sheets?.[pg.key]?.locked;
 const insert=$('paperTools').querySelector('[data-act="print:insert"]');if(insert)insert.disabled=paperLocked(pg);
 for(const box of $('paper').querySelectorAll('[data-piece]')){
  box.classList.toggle('pTileActive',!!paperSection&&box.dataset.piece===activeTile&&(!box.closest('[data-slot]')||+box.closest('[data-slot]').dataset.slot===stepIdx))
 }
}
function selectPaperLayer(slot,layer,piece){
 if(slot)stepIdx=+slot.dataset.slot;
 chosenLayer=layer?.dataset.layer||(piece?'parts':'model');
 activeTile=piece?.dataset.piece||'';styleTab=false;
 $('paper').querySelectorAll('.pSelected').forEach(el=>el.classList.remove('pSelected'));
 if(layer&&!paperLocked())layer.classList.add('pSelected')
}
function showPaperSettings(e){
 if(mode!=='page'||paperPreview||!activeSheet||paperOrbit||layoutDrag)return;
 const piece=e.target.closest('[data-piece]'),layer=e.target.closest('[data-layer]'),slot=e.target.closest('[data-slot]');
 if(!layer&&!piece)return;
 selectPaperLayer(slot,layer,piece);
 if(denyPaper())return panelOnly(true);
 const names={model:rfT("print.540571322"),parts:rfT("ui.749559b9b"),stock:rfT("ui.749559b9b"),unit:stepStyle(activeSheet,stepIdx).callout?rfT("print.e599bc70e"):rfT("print.e13dfa0f3"),number:rfT("print.e38900a9a"),colors:rfT("print.71bb7ef60"),size:rfT("print.b93e7ad2a"),text:rfT("print.93970437e"),photo:rfT("print.e917d9ed8"),arrow:rfT("print.e917d9ed8"),flip:rfT("print.e917d9ed8")};
 paperSection=names[chosenLayer]||'';
 panelOnly(true)
}
// Global formatting leaves locked steps and sheets with their previous effective appearance.
function preserveLocks(fn){
 const prev=globalStyle(),p=project.page;
 const pinned=new Set(pagePlan().filter(pg=>p.sheets?.[pg.key]?.locked).flatMap(pg=>pg.steps));
 const steps=project.steps.filter((t,i)=>t.locked||pinned.has(i)).map(t=>[t,{...t.sty}]);
 const pages=Object.values(p.sheets||{}).filter(x=>x.locked).map(x=>[x,{...x.style}]);
 fn();
 for(const [t,style] of steps)if(t.sty)Object.assign(t.sty,style);
 const next=globalStyle();
 for(const [k,v] of Object.entries(prev))if(v!==next[k]){
  for(const [t,style] of steps)if(t.locked&&!t.pinnedLayout&&!isSheetKey(k))(t.sty??={})[k]=style[k]??v;
  for(const [rec,style] of pages)(rec.style??={})[k]=style[k]??v
 }
}


function printPanel(pg){
 const isSteps=pg.kind==='s',p=project.page,step=project.steps[stepIdx],s=styleTab?globalStyle():isSteps?stepStyle(pg,stepIdx):sheetStyle(pg),rec=p.sheets?.[pg.key];
 const input=(k,name)=>{
  const v=s[k];
  if(typeof v==='boolean')return toggleField(k,name,v);
  if(typeof v==='number')return numField(k,name,v,paperLimits(k),['zoom','partScale','quantity','thick'].includes(k)?1:.1);
  if(k.endsWith('Font')||paintOptions[k])return pickField(k,name,k==='camera'?cameraLabels:Object.fromEntries((paintOptions[k]||paperFonts).map(x=>[x,RFText.label(x)])),v);
  return field(k,name,'<input #FIELD# type="color" value="'+v+'">')
 };
 const controls=(...rows)=>rows.map(([k,n])=>input(k,n)).join('');
 const font=k=>controls([k+'Font',rfT("print.df12865c0")],[k+'Bold',rfT("print.70c49280c")],[k+'Size',rfT("print.99a2ace08")],[k+'Color',rfT("engine.84b22ed2a")]);
 const pad=k=>("<div class=\"pCaption\">"+rfT("print.27f0b76ed")+"</div><div class=\"padGrid\">")+controls([k+'Left',rfT('print.left')],[k+'Right',rfT('print.right')],[k+'Top',rfT('print.top')],[k+'Bottom',rfT('print.bottom')])+'</div>';
 const box=k=>controls([k+'Fill',rfT("print.2a78eaa17")],[k+'Bg',rfT("print.b59390bb2")],[k+'Border',rfT('print.border')],[k+'Ink',rfT("print.2553243c2")],[k+'Width',rfT("print.c26012361")],[k+'Radius',rfT("print.66d905d49")],[k+'X',rfT("print.9aceaeb46")],[k+'Y',rfT("print.2f098c299")])+pad(k);
 const range=(k,n)=>field(k,n,'<input #FIELD# type="range" min="'+paperLimits(k)[0]+'" max="'+paperLimits(k)[1]+'" value="'+s[k]+'">')+input(k,rfT("print.87ad30001"));
 const compactRange=(k,n)=>{
  const attrs=' data-change="print:'+k+'" min="'+paperLimits(k)[0]+'" max="'+paperLimits(k)[1]+'" step="1" value="'+s[k]+'" aria-label="'+esc(n)+'"';
  return '<div class="pField pRange"><span>'+esc(n)+'</span><input type="range"'+attrs+'><input type="number"'+attrs+'>%</div>'
 };
 const turns='<div class="pActions pTurns">'+pc('turn/-90','↶ 90°')+pc('flipModel',rfT("print.ffa253fd8"))+pc('turn/90','↷ 90°')+'</div>';
 const basic=!prefs.paperAll&&!paperSection;
 if(!styleTab&&isSteps&&paperSection===rfT("print.20a02960d")&&!pullChoices(stepIdx).length)paperSection='';
 const section=(name,body)=>paperSection?(paperSection===name?'<div class="pFocus"><h3>'+esc(name)+'</h3>'+body+'</div>':''):paperGroup(name,body);
 const tile=selectedTile(pg);
 const editTile=tile?'<div class="pTileTools"><div>'+esc(meta(tile.r.id).name)+("</div><small>"+rfT("print.c6164a26a")+"</small>")+
  '<div class="pActions">'+pc('tile/-90','↶ 90°')+pc('tile/90','↷ 90°')+pc('tile/reset',rfT("print.058f162d2"))+'</div></div>':'';
 let html='<div class="pTabs">'+pc('format',rfT("print.b9563c38a"),!styleTab)+pc('global',rfT("print.06c268d12"),styleTab)+'</div><div class="pPanel">';
 html+='<div class="pTier">'+(paperSection?pc('closeFocus',ic('left')+(prefs.paperAll?rfT("print.c77dfd1d3"):rfT("print.313d25c60"))):pc('tier',prefs.paperAll?rfT("print.92c5aeb5e"):rfT("print.431167381"),false,rfT("print.4cd3e6ef7")))+'</div>';
 if(styleTab){
  const names=['Стандартный',...savedStyles().map(x=>x.name)];
  html+=pickField('profile',rfT("print.f6a2879f7"),Object.fromEntries(names.map(v=>[v,v==='Стандартный'?RFText.label(v):v])),p.profile||'Стандартный');
  if(!basic)html+='<div class="pActions">'+pc('saveStyle',rfT("ui.4864057d6"))+pc('saveAs',rfT("print.928d3f146"))+'</div>'
 }else{
  if(isSteps){
   const tabs=pg.steps.map(j=>pc('step/'+j,(project.steps[j].locked?ic('check'):lockIcon(angleSource(j)!==j))+rfT('engine.step',j+1),stepIdx===j,stepName(project,j)+' · '+(project.steps[j].locked?rfT("print.d0ef9ba7b"):angleSource(j)===j?rfT("print.ebac305f7"):(rfT("print.c292be871")+" ")+(angleSource(j)+1)))).join('');
   html+='<div class="pSteps" style="--stepCols:'+(pg.steps.length===4?2:Math.min(3,pg.steps.length))+'">'+tabs+'</div>';
   const plan=nodePlan(project),caption=nodeLabel(project,stepIdx,plan)||installLabel(plan.mounts[stepIdx]);
   if(caption)html+='<div class="pNodeInfo">'+ic('folder')+esc(caption)+'</div>';
   if(!rec?.locked)html+='<div class="pStepLock">'+pc('stepLock',lockIcon(step.locked)+(step.locked?rfT("print.fee1f6448"):rfT("print.c229165d0")),!!step.locked)+'</div>'
  }
  if(!isSteps&&pg.kind==='e'&&step.locked&&!rec?.locked)return html+'<div class="pStepLock">'+pc('origin',rfT("print.ae501e423"))+'</div></div>';
  if(rec?.locked)return html+'<div class="pStepLock">'+pc('lock',lockIcon(true)+rfT("print.cafab326f"),true)+'</div></div>';
  if(isSteps&&step.locked)return html+'</div>';
  if(!basic&&!paperSection)html+='<div class="pActions">'+pc('reset',rfT("print.2c44d6636"))+pc('all',rfT("print.bf4b9db2c"))+'</div>'
 }

 if(!styleTab&&isSteps&&paperSection===rfT("print.20a02960d"))return html+("<div class=\"pFocus\"><h3>"+rfT("print.20a02960d")+"</h3>")+pullControls(stepIdx)+'</div></div>';
 if(basic){
  if(isSteps&&!styleTab){
   html+=("<div class=\"quickGroup\"><h3>"+rfT("print.540571322")+"</h3>")+angleControl(stepIdx)+turns+compactRange('zoom',rfT("print.0062a6051"))+input('camera',rfT("print.065e0f58f"))+
    '<div class="pActions">'+pc('resetView',rfT("print.0f0d59713"))+pc('center',rfT("print.04af9c709"))+'</div></div>';
   html+=("<div class=\"quickGroup\"><h3>"+rfT("print.2dd8cd4b9")+"</h3>")+controls(['number',rfT("print.e38900a9a")],['parts',rfT("ui.749559b9b")])+
    (s.parts?compactRange('partScale',rfT("print.a7e528bc7")):'')+controls(['highlight',rfT("print.276d8b31e")],['preview',rfT("print.e13dfa0f3")])+'</div>';
   html+=("<small class=\"pHint\">"+rfT("print.f70686935")+"</small>");
  }else{
   html+=("<div class=\"quickGroup\"><h3>"+rfT("print.97e20f839")+"</h3>")+controls(['frame',rfT("print.1bee61394")],['cols',rfT("print.59fed60a7")],['rows',rfT("print.796140339")])+'</div>';
   if(styleTab)html+=("<div class=\"quickGroup\"><h3>"+rfT("print.84341cd28")+"</h3>")+controls(['number',rfT("print.e38900a9a")],['parts',rfT("ui.749559b9b")])+compactRange('partScale',rfT("print.a7e528bc7"))+controls(['highlight',rfT("print.276d8b31e")],['glow',rfT("print.ac0c68df2")])+'</div>';
   else html+=("<div class=\"quickGroup\"><h3>"+rfT("engine.3551a28a7")+"</h3>")+compactRange('partScale',rfT("print.a7e528bc7"))+controls(['countSize',rfT("print.9c7551442")])+'</div>'
  }
  return html+'</div>'
 }

 html+=section(rfT("print.6ce9b2110"),controls(['fill',rfT("print.2a78eaa17")],['paper',rfT("print.ce6e517ad")],['frame',rfT('print.border')],['weight',rfT("print.da7cba759")],['line',rfT("print.2553243c2")],['radius',rfT("print.66d905d49")],['cols',rfT("print.59fed60a7")],['rows',rfT("print.796140339")],['rule',rfT("print.608094eaa")],['ruleWidth',rfT("print.f1984a936")],['gx',rfT("print.86e4b0555")],['gy',rfT("print.191e705a7")]));
 if(!styleTab&&isSteps){
  html+=section(rfT("print.540571322"),angleControl(stepIdx)+'<div class="pActions">'+pc('turn/-90','↶ 90°')+pc('flipModel',rfT("print.ffa253fd8"))+pc('turn/90','↷ 90°')+'</div>'+range('zoom',rfT("print.0062a6051"))+
   controls(['rx',rfT("print.d78c99efa")],['ry',rfT("print.1807a9a2b")],['rz',rfT("print.6a7f455b0")],['camera',rfT("engine.a71a775fd")])+(s.camera==='custom'?controls(['az',rfT("print.361edc2c8")],['el',rfT("print.12357c118")],['roll',rfT("print.b3a6319af")]):'')+
   pc('resetView',rfT("print.27a936ce3")));
  if(pullChoices(stepIdx).length)html+=section(rfT("print.20a02960d"),pullControls(stepIdx));
  html+=section(rfT("print.e917d9ed8"),controls(['number',rfT("print.e38900a9a")],['parts',rfT("ui.749559b9b")],['preview',rfT("print.e13dfa0f3")],['callout',rfT("print.e599bc70e")],['highlight',rfT("print.276d8b31e")])+
   '<div class="pActions">'+pc('insert',rfT("print.31e5ef410"))+pc('center',rfT("print.04af9c709"))+'</div>'+
   (step.freeText?pc('text',rfT("print.b26690ac5")):'')+(step.arrow?pickField('arrow',rfT("print.78fc844e3"),Object.fromEntries('↑↓←→↖↗↘↙'.split('').map(v=>[v,v])),step.arrow):'')+
   (step.extras?.size?pickField('ruler',rfT("print.b93e7ad2a"),Object.fromEntries((counts(project,stepIdx).length?counts(project,stepIdx):counts(project)).map(a=>[a.id,meta(a.id).name])),step.ruler):'')+
   ['photo','text','arrow','flip','size','colors','stock'].filter(k=>k==='photo'?step.photo:k==='text'?step.freeText:k==='arrow'?step.arrow:step.extras?.[k]).map(k=>pc('remove/'+k,(rfT("print.756d2dcc3")+" ")+layerNames[k])).join(''))
 }
 if(styleTab||isSteps){
  html+=section(rfT("print.e38900a9a"),input('number',rfT("print.e21d18323"))+font('num')+pad('num'))+
   section(rfT("ui.749559b9b"),editTile+input('parts',rfT("print.e21d18323"))+range('partScale',rfT("print.8708c0f72"))+box('parts')+("<div class=\"pCaption\">"+rfT("print.576698c4d")+"</div>")+font('count')+controls(['countPlace',rfT("print.1de91af12")],['countX',rfT("print.7c52ec94d")],['countY',rfT("print.436ca8310")]))+
   section(rfT("print.c435b5d86"),controls(['highlight',rfT("print.c996778be")],['glow',rfT("print.ac0c68df2")],['thick',rfT("print.74363f872")]))+
   section(rfT("print.e13dfa0f3"),input('preview',rfT("print.e21d18323"))+box('unit')+controls(['multiplier',rfT("print.d9d68f1a5")],['quantity',rfT("print.576698c4d")])+font('unit'))+
   section(rfT("print.e599bc70e"),input('callout',rfT("print.e21d18323"))+box('call')+controls(['separator',rfT("print.afb9a7edd")],['arrowType',rfT("print.78fc844e3")],['arrowColor',rfT("print.8a534f90e")],['arrowWidth',rfT("print.c26012361")])+font('call'))+
   section(rfT("print.b93e7ad2a"),input('lengthLabel',rfT("print.2d9e3bd13"))+box('size')+font('size'))+
   section(rfT("print.71bb7ef60"),input('colorNames',rfT("print.1fff5fa44"))+box('colors')+font('colors'))+
   section(rfT("print.93970437e"),font('note'))
 }
 if(!isSteps&&!styleTab&&paperSection===rfT("ui.749559b9b"))html+=section(rfT("ui.749559b9b"),editTile+range('partScale',rfT("print.8708c0f72"))+font('count')+input('countPlace',rfT("print.1de91af12")));
 if(!isSteps&&!styleTab&&paperSection===rfT("print.93970437e"))html+=section(rfT("print.93970437e"),font('note'));
 if(!isSteps&&!styleTab)html+='<div class="pActions">'+pc('insert',rfT("print.31e5ef410"))+(rec?.freeText?pc('text',rfT("print.b26690ac5"))+pc('remove/text',rfT("print.4e6a3ad48")):'')+(rec?.photo?pc('remove/photo',rfT("print.cfb2b1520")):'')+'</div>';
 return html+'</div>'
}
const layerNames={get photo(){return rfT("print.56a1fd528")},get text(){return rfT("print.93970437e")},get arrow(){return rfT("print.78fc844e3")},get flip(){return rfT("print.4dc951068")},get size(){return rfT("print.b93e7ad2a")},get colors(){return rfT("print.71bb7ef60")},get stock(){return rfT("engine.3551a28a7")}};
function paperUI(){
 livePrint=null;
 if(paperOrbit)stopPaperOrbit(null,true,false);
 if(layoutDrag){
  const d=layoutDrag;layoutDrag=null;for(const line of d.lines)line?.remove();
  if(d.layer.hasPointerCapture?.(d.id))d.layer.releasePointerCapture(d.id)
 }
 if(mode!=='page')return;pickPictures.clear();const pages=pagePlan();paperIndex=clamp(paperIndex,0,pages.length-1);const pg=activeSheet=pages[paperIndex];
 if(!pg.steps.includes(stepIdx))stepIdx=pg.i;
 $('progress').textContent=(rfT("print.bc625c944")+" ")+(paperIndex+1)+' / '+pages.length;
 document.querySelectorAll('[data-act="back"]').forEach(b=>b.disabled=paperIndex===0);
 document.querySelectorAll('[data-act="forward"]').forEach(b=>b.disabled=paperIndex===pages.length-1);
 const side=document.querySelector('#stepsPane h3');if(side)side.textContent=rfT("print.aeb17a3c8");
 const tools=$('paperTools');
 tools.innerHTML=pc('minus','−')+pc('zoom',pageZoom+'%',false,rfT("print.194dec4cc"))+pc('plus','＋')+pc('setup',rfT("print.04417e3ce"))+(pg.kind==='s'?pc('layout',rfT("print.8def7e1ac")):'')+pc('insert',rfT("print.16e0462d7"))+pc('lock',lockIcon(project.page.sheets?.[pg.key]?.locked)+(project.page.sheets?.[pg.key]?.locked?rfT("print.cafab326f"):rfT("print.73978f5c2")),!!project.page.sheets?.[pg.key]?.locked)+pc('preview',paperPreview?rfT("print.0815ec99a"):rfT("print.ef4567f92"),paperPreview);
 document.body.classList.toggle('paperPreview',paperPreview);
 const seq=$('sequence'),prev=seq.scrollTop;
 seq.innerHTML=pages.map((g,n)=>pc('page/'+n,'<div class="pMini" id="pm'+n+'"></div><small>'+(n+1)+' · '+(g.kind==='s'?(g.steps.length>1?rfT('print.stepsRange',1+g.i,1+g.steps.at(-1)):rfT('engine.step',1+g.i)):g.kind==='b'?rfT("engine.3551a28a7"):(rfT("ui.749559b9b")+" ")+(g.i+1))+'</small>',n===paperIndex)).join('');
 seq.scrollTop=prev;
 const box=$('paper'),{w,h}=sheetSpec();
 box.innerHTML='<div class="pWrap" style="width:'+Math.round(Math.max(150,Math.min((box.clientWidth||850)-42,((box.clientHeight||720)-48)*w/h))*pageZoom/100)+'px">'+pageHTML(pg,1)+'</div>';
 box.classList.toggle('pLocked',!!project.page.sheets?.[pg.key]?.locked||paperPreview);
 panelOnly();
 const mark=++stamp,order=pages.map((_,j)=>j).sort((a,b)=>Math.abs(a-paperIndex)-Math.abs(b-paperIndex));let cursor=0;
 function previewPage(){if(mode!=='page'||stamp!==mark||cursor===order.length)return;const j=order[cursor++],mini=$('pm'+j);if(mini)mini.innerHTML=pageHTML(pages[j],0);if(cursor<order.length)requestAnimationFrame(previewPage)}
 requestAnimationFrame(previewPage)
}
function paperModify(fn){
 const old=activeSheet?.key;
 change(()=>{fn();let n=pagePlan().findIndex(g=>g.key===old);if(n>=0)paperIndex=n})
}
function setStyleValues(changes){
 const p=project.page,t=project.steps[stepIdx];for(let [k,x] of Object.entries(changes)){
  if(styleTab)(p.style??={})[k]=x;
  else if(isSheetKey(k)||activeSheet.kind!=='s')pageRecord(activeSheet).style[k]=x;
  else {setOwnView(stepIdx,true);(t.sty??={})[k]=x}
 }
}
function printChange(el){
 const k=el.dataset.change.slice(6),v=el.type==='checkbox'?el.checked:el.value,p=project.page,t=project.steps[stepIdx];
 if(!styleTab&&denyPaper())return panelOnly();
 if(k==='pullItem'){pullId=v;return panelOnly()}
 if(k==='pullDir'||k==='pullMM')return pullApply(k,v);
 paperModify(()=>{
  const apply=()=>{
   if(k==='profile'){p.profile=v;p.style={...(savedStyles().find(o=>o.name===v)?.style||printDefaults)};return}
   if(k==='arrow'||k==='ruler'){t[k]=v;return}
   setStyleValues(cleanPaperStyle({[k]:v}))
  };
  if(styleTab)preserveLocks(apply);else apply()
 })
}
function reflow(layout,follow){
 const pg=activeSheet;
 if(pg.kind!=='s'||!Object.hasOwn(layouts,layout)||project.page.sheets?.[pg.key]?.locked||paperPreview)return;
 paperModify(()=>{
  const rec=pageRecord(pg);
  if(follow)for(let [key,r] of Object.entries(project.page.sheets))if(!r.locked&&key[0]==='s'&&+key.slice(1)>pg.i){delete r.layout;delete r.follow}
  if(rec.follow&&!follow){const next=pg.i+layouts[layout][0]*layouts[layout][1];if(next<project.steps.length){const after=pageRecord({key:'s'+next});if(!after.layout&&!after.locked){after.layout=rec.layout;after.follow=true}}}
  rec.layout=layout;rec.follow=follow
 })
}
// Document settings have their own Apply/Cancel cycle, independent of a step.
function paperSetup(){
 const p=project.page,pg=activeSheet;
 const guide=sheetStyle(pg).includeScale;
 const row=(text,control)=>'<label class="pField"><span>'+text+'</span>'+control+'</label>';
 const check=(id,label,state)=>row(label,'<input id="'+id+'" type="checkbox" '+(state?'checked':'')+'>');
 const html='<div class="pageSetupForm">'+
  row(rfT("print.3f6f9c70a"),'<select id="sheetSize">'+opts(Object.keys(sheetSizes).map(v=>[v,v]),p.size||'A4')+'</select>')+
  check('sheetLand',rfT("print.fcd4f8a8b"),p.land)+
  row(rfT("print.15e310484"),'<input id="sheetMargin" required type="number" min="0" max="40" step="any" value="'+(p.margin??10)+'">')+
  check('sheetList',rfT("print.25106bfc3"),p.bom)+
  check('sheetScale',rfT("print.4ba6fb24d"),guide)+'</div>';
 modal(rfT("print.04417e3ce"),html,rfT("ui.768af6776"),()=>{
  const margin=$('sheetMargin');
  if(!margin.reportValidity())return false;
  const size=$('sheetSize').value,land=$('sheetLand').checked,bom=$('sheetList').checked,scale=$('sheetScale').checked;
  paperModify(()=>{
   p.size=size;p.land=land;p.margin=Number(margin.value);p.bom=bom;
   if(guide!==scale){
    const was=globalStyle().includeScale;
    for(const settings of Object.values(p.sheets||{}))if(settings.locked)settings.style.includeScale??=was;
    p.guide=scale;(p.style??={}).includeScale=scale;
    for(const settings of Object.values(p.sheets||{}))if(!settings.locked)delete settings.style?.includeScale
   }
   if(!bom&&pg.kind==='b')paperIndex=0
  })
 })
}

function printAction(act,el){
 const [a,v]=act.split('/'),t=project.steps[stepIdx],p=project.page,pg=activeSheet;
 if(a==='origin'){paperSection=activeTile='';paperIndex=pagePlan().findIndex(g=>g.steps.includes(pg.i));stepIdx=pg.i;return paperUI()}
 if(['format','global','page','step','lock','stepLock','tier','closeFocus','preview'].includes(a))paperSection=activeTile='';
 const sheetLocked=!!p.sheets?.[pg.key]?.locked;
 if(['layout','stepLock'].includes(a)&&(sheetLocked||paperPreview))return denyPaper(pg);
 if(a==='lock'&&paperPreview)return;
 if(!['format','global','tier','closeFocus','page','step','preview','plus','minus','zoom','lock','stepLock','layout','setup','saveAs','saveStyle'].includes(a)&&denyPaper(pg))return;
 switch(a){
  case 'pull':case 'pullEdit':case 'pullFlip':case 'pullBack':return pullApply(a,v);
  case 'ownView':return paperModify(()=>setOwnView(stepIdx,!t.ownView));
  case 'tier':prefs.paperAll=!prefs.paperAll;remember();return panelOnly(true);
  case 'closeFocus':return panelOnly(true);
  case 'stepLock':if(pg.kind==='s')return paperModify(()=>{pinFormat(pg,stepIdx,!t.locked);if(t.locked)delete t.locked;else t.locked=true});return;
  case 'tile':{
   const tile=selectedTile(pg);if(!tile)return;
   return paperModify(()=>{
    if(pg.kind!=='b')setOwnView(stepIdx,true);
    const map=tile.owner.tileAngles??={};
    if(v==='reset'){delete map[tile.key];return}
    const angles=map[tile.key]||baseAngles([.82,1.18,1.05]);
    map[tile.key]=[(angles[0]+Number(v))%360,angles[1]]
   })
  }
  case 'format':case 'global':styleTab=a==='global';$('right').scrollTop=0;return paperUI();
  case 'preview':paperPreview=!paperPreview;paperUI();return requestAnimationFrame(paperUI);
  case 'zoom':case 'plus':case 'minus':pageZoom=a==='zoom'?100:clamp(pageZoom+(a==='plus'?10:-10),30,300);return paperUI();
  case 'page':paperIndex=+v;chosenLayer='model';return paperUI();
  case 'step':stepIdx=+v;chosenLayer='model';$('right').scrollTop=0;return paperUI();
  case 'setup':return paperSetup();
  case 'lock':return paperModify(()=>{
   const rec=pageRecord(pg);rec.locked=!rec.locked;
   if(pg.kind==='s')for(const i of pg.steps){
    const row=project.steps[i];if(row.locked)continue;
    pinFormat(pg,i,rec.locked)
   }
   if(pg.kind==='s'&&rec.locked){rec.layout=pg.layout;rec.span=pg.steps.length}
   else delete rec.span
  });
  case 'turn':case 'flipModel':{let k=a==='turn'?'ry':'rx',val=stepStyle(pg,stepIdx)[k]+(a==='turn'?+v:180);return paperModify(()=>setStyleValues({[k]:val%360}))}
  case 'resetView':return paperModify(()=>{setOwnView(stepIdx,true);for(let k of viewKeys)delete t.sty?.[k];delete t.pos?.model});
  case 'reset':return paperModify(()=>{pageRecord(pg).style={};if(pg.kind==='s'){setOwnView(stepIdx,true);t.sty={}}});
  case 'center':return paperModify(()=>{if(pg.kind==='s')setOwnView(stepIdx,true);delete (pg.kind==='s'?t:pageRecord(pg)).pos?.[chosenLayer]});
  case 'all':return paperModify(()=>preserveLocks(()=>{
   const values={...pageRecord(pg).style,...(pg.kind==='s'?stepValues(formatOwner(stepIdx)?.sty):{})};Object.assign(p.style??={},values);
   for(const k of Object.keys(values)){for(const r of Object.values(p.sheets))if(!r.locked)delete r.style?.[k];for(const u of project.steps)if(!u.locked)delete u.sty?.[k]}
  }));
  case 'saveStyle':case 'saveAs':{
   const save=name=>{if(!name||name==='Стандартный')return notify(rfT("print.39da30597"));name=name.slice(0,40);
    const all=savedStyles().filter(x=>x.name!==name);all.push({name,style:globalStyle()});localStorage.setItem('rf-paper-styles',JSON.stringify(all));paperModify(()=>p.profile=name);notify(rfT("print.f2d045bd2"))};
   if(a==='saveStyle'&&p.profile&&p.profile!=='Стандартный')return save(p.profile);
   return ask(rfT("print.26d5808f3"),rfT("ui.3de49828e"),rfT("print.67656e1e7"),save)
  }
  case 'layout':return modal(rfT("print.4bb834c5e"),'<div class="layoutGrid">'+Object.entries(layoutLabels).map(([id,title])=>{
   const [x,y]=layouts[id];return '<label><input type="radio" name="rfLayout" value="'+id+'" '+(pg.layout===id?'checked':'')+'><span style="grid-template-columns:repeat('+x+',1fr)">'+Array.from({length:x*y},(_,n)=>'<b>'+(n+1)+'</b>').join('')+'</span>'+title+'</label>'}).join('')+("</div><label class=\"pField\">"+rfT("print.6b0abc0f6")+"<input type=\"checkbox\" id=\"following\"></label>"),rfT("ui.768af6776"),()=>reflow(document.querySelector('input[name=rfLayout]:checked').value,$('following').checked));
  case 'insert':return menu(el,Object.entries(layerNames).filter(([k])=>pg.kind==='s'||['photo','text'].includes(k)).map(([k,l])=>['print:'+k,l]));
  case 'photo':chosenLayer='photo';return actPhoto();
  case 'text':{const target=pg.kind==='s'?t:p.sheets?.[pg.key];chosenLayer='text';return modal(rfT("print.fad9eba0d"),'<textarea class="pText" id="paperText" rows="6" maxlength="2000">'+esc(target?.freeText||'')+'</textarea>',rfT("ui.768af6776"),()=>paperModify(()=>{(pg.kind==='s'?t:pageRecord(pg)).freeText=$('paperText').value.trim()}))}
  case 'arrow':chosenLayer='arrow';return paperModify(()=>t.arrow='→');
  case 'size':case 'colors':case 'stock':case 'flip':
   chosenLayer=a;return paperModify(()=>{(t.extras??={})[a]=true;if(a==='size'&&!t.ruler){const list=project.items.filter(z=>z.s===stepIdx);t.ruler=(list.find(z=>meta(z.id).measure)||list[0])?.id}});
  case 'remove':return paperModify(()=>{if(pg.kind!=='s'){const r=pageRecord(pg);delete r.pos?.[v];delete r[v==='text'?'freeText':v];return}if(v==='text')t.freeText='';else if(v==='photo'||v==='arrow')t[v]='';else delete t.extras?.[v];delete t.pos?.[v]})
 }
}
function actPhoto(){$('artUpload').value='';$('artUpload').click()}
// The guide overlay is a transient child of the on-screen sheet only.
// Store the original (unsnapped) mouse delta, so Alt never accumulates offsets.
let layoutDrag=null;
const paperSnapRadius=5;
function paperTargets(root,layer){
 const out=[[],[]],own=layer.dataset.layer;
 const record=(rect,priority)=>{
  if(!rect.width||!rect.height)return;
  out[0].push({points:[rect.left,rect.left+rect.width/2,rect.right],priority});
  out[1].push({points:[rect.top,rect.top+rect.height/2,rect.bottom],priority})
 };
 for(const el of root.querySelectorAll('.pLayer')){
  if(el!==layer)record(el.getBoundingClientRect(),el.dataset.layer===own?0:1)
 }
 for(const el of root.querySelectorAll('.pSlot,.pSlots,.pInventory'))record(el.getBoundingClientRect(),2);
 record(root.getBoundingClientRect(),3);
 return out
}
function paperSnapAxis(from,to,bound1,bound2,delta,refs,alt){
 const low=Math.min(bound1-from,bound2-to),high=Math.max(bound1-from,bound2-to);
 const raw=clamp(delta,low,high);
 let best={delta:raw,line:null,distance:Infinity,priority:Infinity};
 if(alt)return best;
 const coordinates=[from,(from+to)/2,to];
 for(const ref of refs)for(let i=0;i<3;i++)for(let j=0;j<3;j++){
  // Centres line up with centres. Both edges can align or meet.
  if((i===1)!==(j===1))continue;
  const line=ref.points[j],desired=line-coordinates[i],distance=Math.abs(desired-raw);
  if(distance>paperSnapRadius||desired<low-.01||desired>high+.01)continue;
  const priority=ref.priority+(i!==j?4:0);
  if(distance<best.distance-.01||Math.abs(distance-best.distance)<=.01&&priority<best.priority)
   best={delta:clamp(desired,low,high),line,distance,priority}
 }
 return best
}
function drawPaperGuide(d,axis,line){
 let guide=d.lines[axis];
 if(line==null){if(guide)guide.hidden=true;return}
 if(!guide){
  guide=document.createElement('i');guide.className='pSnapGuide '+(axis?'guideY':'guideX');guide.setAttribute('aria-hidden','true');
  d.root.append(guide);d.lines[axis]=guide
 }
 guide.style[axis?'top':'left']=(line-(axis?d.page.top:d.page.left))+'px';guide.hidden=false
}
function movePaperLayer(d,alt){
 d.alt=alt;
 const {r,box,page,layer,base,start,last}=d;
 if(!d.moved&&Math.hypot(last[0]-start[0],last[1]-start[1])<2)return;
 d.moved=true;
 const now=d.root.getBoundingClientRect();
 const x=paperSnapAxis(r.left,r.right,box.left,box.right,last[0]-start[0]+page.left-now.left,d.targets[0],alt);
 const y=paperSnapAxis(r.top,r.bottom,box.top,box.bottom,last[1]-start[1]+page.top-now.top,d.targets[1],alt);
 drawPaperGuide(d,0,x.line);drawPaperGuide(d,1,y.line);
 d.value=[base[0]+100*x.delta/box.width,base[1]+100*y.delta/box.height].map(v=>round(v,4));
 layer.style.setProperty('--dx',String(d.value[0]*box.width/page.width));
 layer.style.setProperty('--dy',String(d.value[1]*box.height/page.width))
}
// Orbit a rendered view, never the physical CAD data. Redraw only the moving picture.
function baseAngles(vector){
 const v=V(vector).normalize();
 return [Math.atan2(v.x,v.z)/RAD,Math.asin(clamp(v.y,-1,1))/RAD]
}
function viewAngles(st,i){
 if(st.camera==='custom')return [st.az,st.el];
 const v=st.camera==='auto'&&project.steps[st.viewIndex??i].view;
 return baseAngles(v?V(v.p).sub(V(v.t)).toArray():presets[st.camera]||presets.iso)
}
function orbitFields(d){return {camera:'custom',az:d.angles[0],el:d.angles[1]}}
function startPaperOrbit(e,layer,piece){
 if(paperLocked())return;
 const pg=activeSheet,i=stepIdx,st=stepStyle(pg,i),tile=piece&&selectedTile(pg);
 if(!tile&&chosenLayer!=='model')return;
 const host=tile?piece:layer,img=host?.querySelector('img');if(!img)return;
 const start=tile?((pg.kind==='b'?tile.owner:stepLayout(pg,i)).tileAngles?.[tile.key]||baseAngles([.82,1.18,1.05])):viewAngles(st,i);
 const box=host.getBoundingClientRect();
 paperOrbit={id:e.pointerId,host,img,sheet:pg,owner:project,i,st,tile,x:e.clientX,y:e.clientY,start,angles:start,moved:false,
  items:tile?null:assemblyItems(project,i),aspect:clamp(Number(img.dataset.aspect)||box.width/box.height||1,.25,4),
  ratio:260/clamp(Math.max(box.width,box.height),220,690)};
 e.preventDefault();host.setPointerCapture(e.pointerId);host.classList.add('pTurning')
}
function orbitMotion(d,e,redraw=true){
 const dx=e.clientX-d.x,dy=e.clientY-d.y;
 if(!d.moved&&Math.hypot(dx,dy)<3)return;
 d.moved=true;
 d.angles=[round((d.start[0]-dx*d.ratio)%360,3),round(clamp(d.start[1]+dy*d.ratio,-89.98,89.98),3)];
 if(!redraw||d.waiting)return;
 d.waiting=true;
 requestAnimationFrame(()=>{
  d.waiting=false;
  if(paperOrbit!==d||project!==d.owner||mode!=='page')return;
  if(!d.tile)return previewOrbit(d);
  const src=artPiece(d.tile.r,d.angles,true);
  if(src?.src)d.img.src=src.src
 })
}
function stopPaperOrbit(e,cancel=false,repaint=true){
 const d=paperOrbit;if(!d||e&&e.pointerId!==d.id)return;
 if(!cancel&&e&&Number.isFinite(e.clientX)&&Number.isFinite(e.clientY))orbitMotion(d,e,false);
 paperOrbit=null;d.host.classList.remove('pTurning');
 if(d.host.hasPointerCapture?.(d.id))d.host.releasePointerCapture(d.id);
 if(!repaint||mode!=='page'||project!==d.owner||activeSheet!==d.sheet)return;
 if(!d.moved)return !cancel&&e?pullMenu(d):panelOnly();
 if(cancel||paperLocked(d.sheet,d.i))return paperUI();
 paperModify(()=>{
  if(d.tile){if(d.sheet.kind!=='b')setOwnView(d.i,true);(d.tile.owner.tileAngles??={})[d.tile.key]=d.angles}
  else {setOwnView(d.i,true);Object.assign(project.steps[d.i].sty??={},orbitFields(d))}
 })
}
$('paper').addEventListener('contextmenu',e=>{if(e.target.closest('[data-layer],[data-piece]'))e.preventDefault()});
$('paper').addEventListener('dblclick',e=>safe(()=>showPaperSettings(e)));
$('right').addEventListener('input',e=>{
 previewPrint(e.target)
});
$('paper').addEventListener('pointerdown',e=>{
 if(![0,2].includes(e.button)||layoutDrag||paperOrbit||paperPreview||!activeSheet)return;
 const slot=e.target.closest('[data-slot]'),layer=e.target.closest('[data-layer]'),piece=e.target.closest('[data-piece]');
 if(!slot&&!piece)return;
 const lastLayer=chosenLayer,lastStep=stepIdx;
 selectPaperLayer(slot,layer,piece);
 if(lastLayer!==chosenLayer||lastStep!==stepIdx)paperSection='';
 if(paperLocked())return panelOnly(true);
 if(e.button===2)return startPaperOrbit(e,layer,piece);
 if(!layer||!slot)return panelOnly();

 const root=slot.closest('.paperRoot'),box=slot.getBoundingClientRect(),r=layer.getBoundingClientRect(),page=root.getBoundingClientRect();
 if(!box.width||!box.height||!page.width)return;
 const t=activeSheet.kind==='s'?project.steps[stepIdx]:project.page.sheets?.[activeSheet.key];if(!t)return;
 const base=(activeSheet.kind==='s'?stepLayout(activeSheet,stepIdx):t).pos?.[chosenLayer]||[0,0],start=[e.clientX,e.clientY];
 e.preventDefault();layer.setPointerCapture(e.pointerId);
 root.querySelectorAll('.pSelected').forEach(el=>el.classList.remove('pSelected'));layer.classList.add('pSelected');
 layoutDrag={box,r,page,root,layer,base,start,last:start,value:base,step:t,i:stepIdx,key:chosenLayer,id:e.pointerId,
  sheet:activeSheet,owner:project,targets:paperTargets(root,layer),lines:[],alt:e.altKey,moved:false}
});
$('paper').addEventListener('pointermove',e=>{
 if(paperOrbit?.id===e.pointerId)return orbitMotion(paperOrbit,e);
 const d=layoutDrag;if(!d||d.id!==e.pointerId)return;
 d.last=[e.clientX,e.clientY];movePaperLayer(d,e.altKey)
});
function finishLayoutDrag(e,cancel=false){
 if(paperOrbit)return stopPaperOrbit(e,cancel);
 const d=layoutDrag;if(!d||e&&e.pointerId!==d.id)return;
 if(!cancel&&e&&Number.isFinite(e.clientX)&&Number.isFinite(e.clientY)){
  d.last=[e.clientX,e.clientY];movePaperLayer(d,e.altKey??d.alt)
 }
 layoutDrag=null;for(const line of d.lines)line?.remove();
 if(d.layer.hasPointerCapture?.(d.id))d.layer.releasePointerCapture(d.id);
 const current=d.owner===project&&mode==='page'&&activeSheet?.key===d.sheet.key;
 if(!current)return;
 // Keep the clicked DOM element alive so the browser can deliver dblclick.
 if(!d.moved&&!cancel)return panelOnly();
 if(!cancel&&d.moved&&d.base.some((v,i)=>Math.abs(v-d.value[i])>.0001)&&!paperLocked(d.sheet)){
  paperModify(()=>{if(d.sheet.kind==='s')setOwnView(d.i,true);(d.step.pos??={})[d.key]=d.value})
 }else paperUI()
}
$('paper').addEventListener('pointerup',e=>finishLayoutDrag(e));
$('paper').addEventListener('pointercancel',e=>finishLayoutDrag(e,true));
$('paper').addEventListener('lostpointercapture',e=>finishLayoutDrag(e,true));
$('paper').addEventListener('scroll',()=>{if(layoutDrag?.moved)movePaperLayer(layoutDrag,layoutDrag.alt)});
function paperDragKey(e){
 if(mode==='page'&&e.code==='Escape'&&e.type==='keydown'&&['print:zoom','print:partScale','print:pullMM'].includes(e.target?.dataset?.change)){
  e.preventDefault();e.stopImmediatePropagation();livePrint=null;paperUI();return
 }
 if(paperOrbit&&e.code==='Escape'&&e.type==='keydown'){
  e.preventDefault();e.stopImmediatePropagation();stopPaperOrbit(null,true);return
 }
 if(!paperOrbit&&!layoutDrag&&mode==='page'&&paperSection&&e.code==='Escape'&&e.type==='keydown'&&!$('dialog').open){
  e.preventDefault();e.stopImmediatePropagation();paperSection='';panelOnly(true);return
 }
 const d=layoutDrag;if(!d)return;
 if(e.code==='Escape'&&e.type==='keydown'){
  e.preventDefault();e.stopImmediatePropagation();finishLayoutDrag(null,true);return
 }
 if(e.key==='Alt'||e.code==='AltLeft'||e.code==='AltRight'){
  e.preventDefault();e.stopImmediatePropagation();movePaperLayer(d,e.type==='keydown')
 }
}
window.addEventListener('keydown',paperDragKey,true);
window.addEventListener('keyup',paperDragKey,true);
window.addEventListener('blur',()=>{if(layoutDrag||paperOrbit)finishLayoutDrag(null,true)});
let printingPaper=false;
async function printDoc(){
 if(printingPaper)return;
 printingPaper=true;
 try{
  const owner=project;
  await prepare(owner.items);
  if(owner!==project){printingPaper=false;return}
  const {w,h}=sheetSpec(),dest=$('prints'),pages=pagePlan();
  dest.innerHTML='<style>@page{size:'+w+'mm '+h+'mm;margin:0} @media print{#prints .paperRoot{width:'+w+'mm;height:'+(h-.05)+'mm}}</style>';
  for(const [j,g] of pages.entries()){
   if(owner!==project)throw Error(rfT("print.fb0d56afe"));
   dest.insertAdjacentHTML('beforeend',pageHTML(g,2));
   if((j+1)%3===0){notify((rfT("print.a15767e69")+" ")+(j+1)+' / '+pages.length);await new Promise(r=>setTimeout(r,0))}
  }
  await Promise.all([...dest.querySelectorAll('img')].map(img=>img.decode?.().catch(()=>{})));
  if(document.fonts)await document.fonts.ready;
  window.print()
 }catch(err){$('prints').innerHTML='';throw err}finally{printingPaper=false}
}
window.addEventListener('afterprint',()=>{$('prints').innerHTML=''});
let printTimer;
window.addEventListener('resize',()=>{clearTimeout(printTimer);if(mode==='page')printTimer=setTimeout(()=>{if(mode==='page'&&!layoutDrag&&!paperOrbit)paperUI()},100)});
