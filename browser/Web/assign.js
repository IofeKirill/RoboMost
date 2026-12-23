import {repository,visual,unpack,ext} from './projects.js';
import {modal,pick,tag,button} from './controls.js';
export async function chooseSource(controller,use,create=false,existing){
 const {dlg,box,save}=modal((create?'Создать программу':'Открыть программу')+' · '+controller);
 const modes=[['python','Python'],['blocks','Блоки'],['diagram','Блок-схема']];
 if(create){
  const k=pick(modes,'python'),name=tag('input');name.value='Программа';name.maxLength=110;
  box.append(tag('label','Название'),name,tag('label','Режим'),k);
  save(()=>use({controller,kind:k.value,code:'',title:name.value.trim()||'Программа'}),'Создать');return
 }
 const list=(await repository.list()).filter(d=>d.kind==='robomost'&&d.payload.controller===controller&&modes.some(([k])=>k===d.payload.kind));
 const input=tag('input');input.type='file';input.accept='.py,.zmblocks,.rmdiagram,.robomost';
 const opts=pick([['','Из файла…'],...(existing?[['this','Из открытого редактора']]:[]),...list.map((d,i)=>[String(i),d.name+' · '+d.payload.kind])],existing?'this':'');
 opts.onchange=()=>input.hidden=!!opts.value;opts.onchange();box.append(opts,input);
 save(async()=>{
  let src,name;
  if(opts.value==='this')return use(existing);
  if(opts.value!==''){const doc=list[+opts.value];src=doc.payload;name=doc.name}
  else{
   const f=input.files[0];if(!f||f.size>134217728)throw Error('Выбери программу или проект до 128 МиБ.');
   name=f.name.replace(/\.[^.]+$/,'');const suffix=f.name.split('.').pop().toLowerCase();
   if(suffix==='robomost')src=await unpack(f);
   else if(suffix==='py')src={kind:'python',controller,code:await f.text()};
   else if(['zmblocks','rmdiagram'].includes(suffix)){
    const model=JSON.parse(await f.text());src={kind:suffix==='zmblocks'?'blocks':'diagram',visual:model,controller:model.controller}
   }
  }
  if(!src||src.controller!==controller||!modes.some(([k])=>k===src.kind))throw Error('Нужна программа для '+controller+'.');
  return use({title:name,controller,kind:src.kind,visual:src.visual,code:src.code||'',vexConfig:src.vexConfig})
 },'Открыть')
}
export async function chooseModel(use){
 const {box,save}=modal('Мои роботы'),models=(await repository.list()).filter(d=>d.kind==='roboforma');
 const list=pick([['','Открыть файл .rforma…'],...models.map((m,i)=>[String(i),m.name])],models.length?'0':'');
 const input=tag('input');input.type='file';input.accept='.rforma';list.onchange=()=>input.hidden=list.value!=='';list.onchange();
 box.append(list,input);
 save(async()=>{
  if(list.value!=='')return use(models[+list.value]);
  let f=input.files[0];if(!f||f.size>134217728)throw Error('Выбери модель RoboForma до 128 МиБ.');
  return use(null,JSON.parse(await f.text()),f.name.replace(/\.rforma$/i,''))
 },'В RoboForma')
}
export function entryFile(o,cells,p){
 if(!['E6','M6','E7'].includes(o.controller))throw Error('Пакет участника поддерживается для ZMROBO.');
 if(!p?.source?.trim())throw Error('Сначала назначь непустую программу.');
 const scale=o.modelScale||1,car=(o.geometry||o.studio?.descriptor)?.kind==='car',mec=o.drive==='mecanum';
 const robot={model:mec?'Mecanum':car?'Car':o.controller,bodySize:scale*(mec?21:car?39.2:18),wheelDiameter:o.wheelDiameter*scale,wheels:o.ports,reversed:o.reversed,cells,
 motorType:o.motorType||'standard',sensors:Object.fromEntries(Object.entries(o.devices||{}).map(([k,d])=>[k,[d.kind,d.x*100*scale,d.z*100*scale,d.angle||0,Math.max(1,Math.min(5,Math.round((d.height||.01)*100*scale))),d.direction==='forward'?'forward':'down']]))};
 if(mec)Object.assign(robot,{controller:o.controller,mecanum:{...o.mecanum,wheelbase:o.mecanum.wheelbase*scale,track:o.mecanum.track*scale}});
 if(car)robot.differential=true;
 const name=p.title.replace(/[/\\\0]/g,'_').slice(0,120),program={kind:p.kind,name:name+'.'+ext[p.kind],source:p.source,project:p.visual};
 const blob=new Blob([JSON.stringify({format:'zmrobo-participant',version:1,robot,program,simulation3d:o})],{type:'application/json'});
 if(blob.size>30000000||new TextEncoder().encode(p.source).length>400000)throw Error('Превышен размер пакета или программы.');
 const a=tag('a');a.href=URL.createObjectURL(blob);a.download=name+'.zmentry';a.click();setTimeout(()=>URL.revokeObjectURL(a.href),30000)
}
export function loadEntry(use){
 const {box,save}=modal('Пакет участника ZMROBO'),input=tag('input');input.type='file';input.accept='.zmentry';box.append(input);
 save(async()=>{
  const f=input.files[0];if(!f||f.size>30000000)throw Error('Выбери файл .zmentry до 30 МБ.');
  const d=JSON.parse(await f.text()),p=d.program,o=d.simulation3d,cells=d.robot?.cells||{};
  if(d.format!=='zmrobo-participant'||d.version!==1||!['E6','M6','E7'].includes(o?.controller)||!['python','blocks','diagram'].includes(p?.kind)||typeof p.source!=='string'||p.source.length>400000||visual(p.kind)&&p.project?.controller!==o.controller||Object.entries(cells).some(([k,v])=>!/^\d+$/.test(k)||+k<1||+k>156||!Number.isFinite(v)))throw Error('Нужен корректный пакет участника 3D с программой для ZMROBO.');
  return use(o,cells,{controller:o.controller,kind:p.kind,title:String(p.name||'Участник').replace(/\.[^.]+$/,''),code:visual(p.kind)?'':p.source,source:p.source,visual:p.project})
 },'Добавить на поле')
}

