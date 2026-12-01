'use strict';
const {randomBytes}=require('node:crypto');
const KEY='zmrobo.personalFields.v1',MAX_ENTRY=12_000_000,MAX_TOTAL=40_000_000,MAX_ENTRIES=100;
const stores=new WeakMap();
const clone=value=>JSON.parse(JSON.stringify(value));
const pick=(value,keys)=>Object.fromEntries(keys.filter(key=>value?.[key]!==undefined).map(key=>[key,clone(value[key])]));
function finiteJSON(value,depth=0){
 if(depth>32)throw Error('Слишком сложное поле.');
 if(typeof value==='number'&&!Number.isFinite(value))throw Error('Поле содержит некорректное число.');
 if(value===null||['string','number','boolean'].includes(typeof value))return;
 if(typeof value!=='object'||!value)throw Error('Некорректные данные поля.');
 for(const entry of Object.values(value))finiteJSON(entry,depth+1);
}
function title(value){const text=String(value??'').trim();if(!text||text.length>100)throw Error('Название полигона: от 1 до 100 символов.');return text;}
function sanitizeField(format,input){
 if(!['2d','3d'].includes(format)||!input||typeof input!=='object'||Array.isArray(input))throw Error('Неизвестный формат полигона.');
 finiteJSON(input);
 const fields=format==='2d'?['title','walls','segments','circles','props','propIds','propSettings','shapes','background','backgroundRect','ballDiameter','bounds','starts','terrain','evacuation','guideTextures','sourceCourse','family','seed','rules','regions']:['version','title','bounds','start','starts','manualStarts','shapes','guides','objects','background','guideTextures','sourceCourse','family','seed','startAnchor'];
 const data=pick(input,fields);
 if(data.sourceCourse)data.sourceCourse=pick(data.sourceCourse,['id','title','family','seed']);
 if(data.rules)data.rules=pick(data.rules,['wallColor','blackWalls','parkingPaintLines','bricks','stones']);
 if(format==='2d'){
  for(const key of ['walls','segments','circles','props','shapes']){data[key]??=[];if(!Array.isArray(data[key]))throw Error('Некорректная геометрия полигона.');}
  if(data.walls.length+data.segments.length+data.circles.length>512||data.props.length>64||data.shapes.length>4000)throw Error('Поле содержит слишком много объектов.');
  if(data.regions!==undefined){if(!Array.isArray(data.regions)||data.regions.length>100)throw Error('Допускается до 100 регионов.');data.regions=data.regions.map(r=>pick(r,['id','name','kind','rect','color','visible']));}
  if(!Array.isArray(data.starts)||!data.starts.length||data.starts.length>8||data.starts.some(p=>!Array.isArray(p)||p.length!==3||p.some(n=>typeof n!=='number'||!Number.isFinite(n))))throw Error('Нужна хотя бы одна стартовая позиция.');
 }else if(data.version!==1||!Array.isArray(data.bounds)||data.bounds.length!==4||!Array.isArray(data.start)||data.start.length!==3||!Array.isArray(data.shapes)||!Array.isArray(data.objects)||data.objects.length>512||data.shapes.length>4000)throw Error('Некорректное поле 3D.');
 if(Buffer.byteLength(JSON.stringify(data))>MAX_ENTRY)throw Error('Полигон больше 12 МБ.');
 return data;
}
function createPersonalFields(context,vscode){
 const storage=context.globalState||context.workspaceState||context;
 if(stores.has(storage))return stores.get(storage);
 let entries=[],queue=Promise.resolve();const listeners=new Set();
 try{const saved=storage.get?.(KEY,[]);if(Array.isArray(saved))for(const e of saved){try{const item={...pick(e,['id','title','format','createdAt','updatedAt']),title:title(e.title),data:sanitizeField(e.format,e.data)};if(typeof item.id==='string'&&!entries.some(old=>old.id===item.id)&&entries.length<MAX_ENTRIES)entries.push(item);}catch{/* One damaged record must not erase the other saved fields. */}}}catch{entries=[];}
 const list=()=>clone(entries);
 const publish=()=>{for(const post of listeners){try{void Promise.resolve(post({kind:'personalFieldsChanged',entries:list()})).catch(()=>{});}catch{}}};
 async function save(next){if(Buffer.byteLength(JSON.stringify(next))>MAX_TOTAL)throw Error('Коллекция полигонов больше 40 МБ.');await storage.update?.(KEY,clone(next));entries=next;publish();}
 const api={list,subscribe(post){listeners.add(post);post({kind:'personalFieldsChanged',entries:list()});return {dispose(){listeners.delete(post);}};},
  async handle(message,post){
   if(message?.kind!=='personalFields')return false;
   const work=async()=>{let changed;
    try{
     const {action}=message;
     if(action==='save'){
      const input=message.entry||{},data=sanitizeField(input.format,input.data);let name=input.title;
      if(name==null){name=await vscode.window.showInputBox({title:'Сохранить в мои полигоны',prompt:'Название полигона',value:data.title||'Мой полигон',validateInput:value=>{try{title(value);}catch(e){return e.message;}}});if(name==null){post({kind:'personalFieldsResult',requestId:message.requestId,entries:list(),cancelled:true});return;}}
      const index=input.id?entries.findIndex(e=>e.id===input.id):-1;if(input.id&&index<0)throw Error('Полигон уже удалён.');
      if(index>=0&&entries[index].format!==input.format)throw Error('Сохрани поле другого формата отдельной копией.');
      if(index<0&&entries.length>=MAX_ENTRIES)throw Error('В коллекции допускается до 100 полигонов.');
      const now=Date.now();changed={id:index>=0?entries[index].id:randomBytes(12).toString('hex'),title:title(name),format:input.format,data,createdAt:index>=0?entries[index].createdAt:now,updatedAt:now};
      const next=list();if(index>=0)next[index]=changed;else next.push(changed);await save(next);
     }else if(action==='delete'||action==='rename'){
      const index=entries.findIndex(e=>e.id===message.id);if(index<0)throw Error('Полигон уже удалён.');const next=list();
      if(action==='delete')next.splice(index,1);
      else{let name=message.title;if(name==null)name=await vscode.window.showInputBox({title:'Переименовать полигон',value:next[index].title});if(name==null){post({kind:'personalFieldsResult',requestId:message.requestId,entries:list(),cancelled:true});return;}next[index].title=title(name);next[index].updatedAt=Date.now();changed=next[index];}
      await save(next);
     }else if(action!=='list')throw Error('Неизвестное действие с полигоном.');
     post({kind:'personalFieldsResult',requestId:message.requestId,entries:list(),...(changed?{entry:clone(changed)}:{})});
    }catch(error){post({kind:'personalFieldsResult',requestId:message.requestId,entries:list(),error:error.message||String(error)});}
   };
   const result=queue.then(work);queue=result.catch(()=>{});await result;return true;
  }
 };
 stores.set(storage,api);return api;
}
module.exports={createPersonalFields,sanitizeField,KEY};
