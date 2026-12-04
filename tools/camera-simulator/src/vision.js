import {VISION_MODELS,cameraPose,labDistance,lineChannels,rgbLab,roadFrame,samplePixel,visibleTargets} from './vision-optics.js';

export const LEGACY_MODES = {
 1:'Выключено',2:'Основные цвета',3:'QR-код',4:'Цветной мяч',5:'Дорога',6:'Лицо',
 7:'Встроенные изображения',8:'Метки',9:'Обучаемые цвета',10:'Обучение лиц',
 11:'Жесты',12:'Обучение предметам',13:'Дорожные знаки',14:'Пять каналов линии'
};
export const E7_MODES = {
 camera:'Камера',face:'Лица',apriltag:'AprilTag',qrcode:'QR-коды',detector:'Объекты',
 color:'Обучаемые цвета',road:'Дорога',gesture:'Жесты',human:'Точки тела',
 classifier:'Классификация объектов',image:'Встроенные изображения'
};

const BASIC_COLORS=[[224,36,36],[39,158,72],[36,85,210],[227,184,28]].map(rgbLab);
const bodyPoints = [
 ['Нос',.50,.13],['Левый глаз',.53,.10],['Правый глаз',.47,.10],['Левое ухо',.57,.13],['Правое ухо',.43,.13],
 ['Левое плечо',.65,.27],['Правое плечо',.35,.27],['Левый локоть',.74,.41],['Правый локоть',.26,.41],
 ['Левое запястье',.82,.54],['Правое запястье',.18,.54],['Левое бедро',.59,.55],['Правое бедро',.41,.55],
 ['Левое колено',.62,.73],['Правое колено',.38,.73],['Левая лодыжка',.66,.93],['Правая лодыжка',.34,.93]
];
const clamp=(x,a,b)=>Math.min(b,Math.max(a,x));
const validRgb=rgb=>Array.isArray(rgb)&&rgb.length===3&&rgb.every(v=>Number.isFinite(v)&&v>=0&&v<=255);
const integer=(v,low,high)=>Number.isInteger(v)&&v>=low&&v<=high;
const learnedKind=mode=>({9:'color',10:'face',12:'classifier',color:'color',face:'face',classifier:'classifier',detector:'detector'})[mode];
const colorSlot=target=>BASIC_COLORS.map(c=>labDistance(rgbLab(target.rgb),c)).reduce((best,v,i,a)=>v<a[best]?i:best,0);
function learnLimit(legacy,kind){
 return (legacy?{color:4,face:10,classifier:4}:{color:20,face:20,classifier:5,detector:20})[kind]||0;
}
function settingFor(legacy,input){
 const v=input&&typeof input==='object'?input:{};
 const learned={};
 for(const kind of ['color','face','classifier','detector']){
  const limit=learnLimit(legacy,kind),source=Array.isArray(v.learned?.[kind])?v.learned[kind]:[];
  learned[kind]=source.slice(0,limit).filter(entry=>entry&&integer(entry.id,1,limit)&&
   (kind==='color'?validRgb(entry.value):typeof entry.value==='string'&&entry.value.length<=80))
   .map(entry=>({id:entry.id,value:entry.value,samples:integer(entry.samples,1,200)?entry.samples:1}));
 }
 const mode=legacy?(integer(v.mode,1,14)?v.mode:1):(Object.hasOwn(E7_MODES,v.mode)?v.mode:'camera');
 return {mode,parameter:integer(v.parameter,0,255)?v.parameter:0,learned,
  road:validRgb(v.road)?v.road.slice():null,inverse:v.inverse===true,
  tolerance:Number.isFinite(v.tolerance)?clamp(v.tolerance,5,70):30};
}

export class VisionCamera{
 constructor(robot,port,device){
  this.robot=robot;
  this.port=port;
  this.model=VISION_MODELS[device.cameraModel];
  this.legacy=device.cameraModel==='be-1743';
  this.saved=settingFor(this.legacy,device.visionSettings);
  this.working=structuredClone(this.saved.learned);
  this.mode=this.saved.mode;
  this.parameter=this.saved.parameter;
  this.samples=[];
  this.readyAt=0;
  this.lamp=false;
  this.voice=0;
  this.frame=null;
 }
 now(){return this.robot.world.time;}
 isReady(){return this.now()+1e-9>=this.readyAt;}
 invalidate(){this.frame=null;}
 powerCycle(){
  this.working=structuredClone(this.saved.learned);
  this.mode=this.saved.mode;this.parameter=this.saved.parameter;
  this.lamp=false;this.voice=0;this.samples=[];
  this.readyAt=this.now();this.invalidate();
 }
 switchMode(mode,parameter=this.parameter,{manual=false}={}){
  if(this.legacy?!integer(mode,1,14):!Object.hasOwn(E7_MODES,mode))throw Error('Неизвестный режим камеры '+this.model.name+'.');
  if(!integer(parameter,0,255))throw Error('Некорректный параметр режима камеры.');
  if(this.mode!==mode){
   const old=learnedKind(this.mode);
   if(old)this.working[old]=structuredClone(this.saved.learned[old]);
   this.samples=[];
   this.readyAt=this.now()+(manual?0:.12);
  }
  this.mode=mode;this.parameter=parameter;
  if(manual){this.saved.mode=mode;this.saved.parameter=parameter;}
  this.invalidate();
 }
 settings(){return structuredClone(this.saved);}
 setTolerance(value){if(Number.isFinite(value)){this.saved.tolerance=clamp(value,5,70);this.invalidate();}}
 toggleInverse(){this.saved.inverse=!this.saved.inverse;this.saved.road=null;this.samples=[];this.invalidate();}
 save(){
  const kind=learnedKind(this.mode);
  if(kind)this.saved.learned[kind]=structuredClone(this.working[kind]);
  this.invalidate();
 }
 clear(){
  const kind=learnedKind(this.mode);
  if(kind){this.working[kind]=[];this.saved.learned[kind]=[];}
  if(this.mode==='road')this.saved.road=null;
  this.samples=[];this.invalidate();
 }
 sample(x,y){
  if(!['road','color'].includes(this.mode))return;
  const hit=samplePixel(this.robot,cameraPose(this.robot,this.port),x,y);
  if(!hit||this.mode==='road'&&!hit.surface)throw Error('Выбери точку на нужной поверхности.');
  if(this.samples.length===3)this.samples=[];
  this.samples.push({x,y,rgb:hit.rgb});
  if(this.mode==='road'&&this.samples.length===3){
   const rgb=this.sampleColor();
   if(rgbLab(rgb)[0]>65&&!this.saved.inverse)throw Error('Выбери три точки на тёмной линии или включи инверсию.');
   this.saved.road=rgb;
  }
  this.invalidate();
 }
 sampleColor(){
  if(this.samples.length!==3)throw Error('Отметь три точки на образце.');
  const [first,...rest]=this.samples;
  if(rest.some(s=>labDistance(rgbLab(s.rgb),rgbLab(first.rgb))>25))throw Error('Три точки должны лежать на одном цвете.');
  return first.rgb.map((_,i)=>Math.round(this.samples.reduce((sum,s)=>sum+s.rgb[i],0)/3));
 }
 learn(id){
  const kind=learnedKind(this.mode),max=learnLimit(this.legacy,kind);
  if(!integer(id,1,max))throw Error('В этом режиме выбери номер образца от 1 до '+max+'.');
  const pose=cameraPose(this.robot,this.port);
  let value;
  if(kind==='color'){
   const sample=samplePixel(this.robot,pose,.5,.5);
   if(!sample)throw Error('Наведи прицел на цвет.');
   value=this.legacy?sample.rgb:this.sampleColor();
   if(labDistance(rgbLab(value),rgbLab(sample.rgb))>this.saved.tolerance)throw Error('Цвет в прицеле отличается от выбранного образца.');
  }else{
   const target=visibleTargets(this.robot,pose).find(t=>
    (kind==='face'?t.kind==='face':['object','cube','can','ball','image'].includes(t.kind))&&
    Math.abs(t.x-.5)<t.width/2&&Math.abs(t.y-.5)<t.height/2);
   if(!target)throw Error('Помести образец в центральный прицел.');
   value=target.value;
  }
  const records=this.working[kind],previous=records.find(record=>record.id===id);
  const duplicate=records.some(record=>record.id!==id&&(kind==='color'?
   labDistance(rgbLab(record.value),rgbLab(value))<10:record.value===value));
  if(duplicate)throw Error('Этот образец уже обучен под другим ID.');
  const samples=kind==='classifier'&&previous?.value===value?Math.min(200,previous.samples+1):1;
  this.working[kind]=[...records.filter(record=>record.id!==id),{id,value,samples}];
  this.invalidate();
 }
 findLearned(kind,target){
  const records=this.working[kind];
  if(kind!=='color')return records.find(record=>record.value===target.value)?.id;
  const candidate=rgbLab(target.rgb);
  let best,delta=this.saved.tolerance;
  for(const row of records){const d=labDistance(rgbLab(row.value),candidate);if(d<delta){best=row.id;delta=d;}}
  return best;
 }
 capture(force=false){
  const at=this.now();
  if(!force&&this.frame&&at>=this.frame.at&&at-this.frame.at<this.model.interval)return this.frame;
  const frame={at,mode:this.mode,targets:[],line:[],data:[],status:'Готова'};
  this.frame=frame;
  if(!this.isReady()){frame.status='Переключение режима…';return frame;}
  const pose=cameraPose(this.robot,this.port);
  if(this.mode===5||this.mode==='road'){
   if(!this.legacy&&!this.saved.road){frame.status='Отметь три точки на линии';return frame;}
   frame.line=roadFrame(this.robot,pose,{color:this.legacy?null:this.saved.road,inverse:this.legacy?this.parameter===1:this.saved.inverse,rejectBranches:!this.legacy});
   if(!this.legacy&&frame.line.length===1)frame.line=[];
   if(this.legacy)frame.data=[frame.line.length?Math.round(frame.line.at(-1)[0]*240):120];
   else if(frame.line.length>=2)frame.targets=[frame.line[0],frame.line.at(-1)].map(([x,y],i)=>({id:i+1,x,y,width:0,height:0,confidence:100,text:''}));
   frame.status=frame.line.length?'Линия найдена':'Линия вне кадра';
   return frame;
  }
  if(this.mode===14){frame.data=lineChannels(this.robot,pose,this.parameter);return frame;}
  if(this.mode===1||this.mode==='camera')return frame;
  const list=visibleTargets(this.robot,pose);
  if(this.legacy)this.legacyFrame(frame,list);
  else this.modernFrame(frame,list);
  frame.status=frame.targets.length?'Целей в кадре: '+frame.targets.length:'Целей нет';
  return frame;
 }
 legacyFrame(frame,list){
  const colorTargets=list.filter(t=>!t.tagged&&Math.max(...t.rgb)-Math.min(...t.rgb)>25);
  const kind=learnedKind(this.mode);
  if(this.mode===2){
   frame.targets=colorTargets.map(t=>({...t,id:colorSlot(t)+1}));
   frame.data=[1,2,3,4].map(id=>frame.targets.filter(t=>t.id===id).length);
   return;
  }
  if(this.mode===9){
   frame.targets=colorTargets.map(t=>({...t,id:this.findLearned('color',t)})).filter(t=>t.id);
   frame.data=[1,2,3,4].map(id=>Number(frame.targets.some(t=>t.id===id)));
   return;
  }
  const expected={3:'qrcode',4:'ball',6:'face',7:'image',8:'tag',10:'face',11:'gesture',13:'sign'}[this.mode];
  frame.targets=list.filter(t=>this.mode===12?['object','can','cube','ball','image'].includes(t.kind):t.kind===expected)
   .map(t=>({...t,id:kind?this.findLearned(kind,t):Number(t.value)}))
   .filter(t=>this.mode===3?/^\d+$/.test(t.value)&&t.id<=237:
    this.mode===4?this.parameter===0||colorSlot(t)+1===this.parameter:
    this.mode===6||this.mode===10||this.mode===12||
    integer(t.id,1,({7:3,8:10,11:3,13:5})[this.mode]||255));
  const target=frame.targets.sort((a,b)=>b.width*b.height-a.width*a.height)[0];
  if(!target)return;
  const [x,y,, ,size]=this.numeric(target);
  if(this.mode===4)frame.data=[x,y];
  else if(this.mode===6)frame.data=[x,y,size];
  else if(this.mode===7)frame.data=[target.id];
  else if(this.mode===12)frame.data=[target.id!=null?target.id-1:0];
  else frame.data=[target.id??0,x,y,this.mode===8?Math.round(target.width*240):size];
 }
 modernFrame(frame,list){
  if(this.mode==='human'){
   const person=list.find(t=>t.kind==='human');
   if(person)frame.targets=bodyPoints.map(([text,x,y],i)=>({id:i+1,
    x:person.x+(x-.5)*person.width,y:person.y+(y-.5)*person.height,width:0,height:0,text,confidence:100}));
   return;
  }
  const kind=learnedKind(this.mode);
  const targetKind={face:'face',apriltag:'apriltag',qrcode:'qrcode',gesture:'gesture',image:'image'}[this.mode];
  const objects=['object','can','cube','ball','image'];
  const selected=list.filter(t=>this.mode==='color'?!t.tagged:
   ['classifier','detector'].includes(this.mode)?objects.includes(t.kind):t.kind===targetKind);
  frame.targets=selected.flatMap(t=>{
   const learned=kind?this.findLearned(kind,t):undefined;
   if(['color','classifier'].includes(this.mode)&&!learned)return [];
   if(this.mode==='apriltag'&&!integer(Number(t.value),0,255))return [];
   if(this.mode==='gesture'&&!integer(Number(t.value),1,6))return [];
   if(this.mode==='image'&&!integer(Number(t.value),1,11))return [];
   const numeric=Number(t.value);
   const id=kind?learned??0:this.mode==='qrcode'?1:Number.isInteger(numeric)?numeric:0;
   return [{...t,id,text:this.mode==='color'?String(id):t.value,confidence:100}];
  }).slice(0,20);
 }
 numeric(t){
  const {width,height}=this.model;
  return [Math.round(clamp(t.x*width,0,this.legacy?width:width-1)),
   Math.round(clamp(t.y*height,0,this.legacy?height:height-1)),
   Math.round(clamp(t.width*width,0,width-1)),Math.round(clamp(t.height*height,0,height-1)),
   Math.round(clamp(Math.max(t.width,t.height)*100,0,100)),t.confidence??100];
 }
 readLegacy(field){
  if(!integer(field,1,14))throw Error('Номер поля BE-1743 — от 1 до 14.');
  const data=this.capture().data;
  return data[field-1]??(this.mode===5&&field===1?120:0);
 }
 readTarget(target,field,{byId=false,text=false}={}){
  if(!integer(target,byId?0:1,byId?255:20))throw Error('Некорректный номер цели или ID камеры.');
  if(!text&&!integer(field,1,byId?6:7))throw Error('Неверный номер поля BE-1756.');
  const targets=this.capture().targets;
  const match=byId?targets.find(t=>t.id===target):targets[target-1];
  if(text)return match?.text??'';
  if(!match)return 0;
  const values=this.numeric(match);
  return byId?values[field-1]:[match.id,...values][field-1];
 }
 describe(){
  const ready=this.isReady();
  return {mode:this.mode,ready,status:ready?(this.frame?.status||'Готова'):'Переключение режима…'};
 }
}

export function visionCommand(robot,action,port,...args){
 const legacy=action.startsWith('legacy_');
 const camera=legacy?Object.values(robot.vision).find(v=>v.legacy):robot.vision[port];
 if(!legacy&&(!integer(port,7,8)||robot.options.controller!=='E7'))throw Error('Камера BE-1756 подключается к P7 или P8 контроллера E7.');
 if(!camera||camera.legacy!==legacy){
  if(action.endsWith('_ready'))return true;
  if(action.endsWith('_text'))return '';
  if(action.endsWith('_read')||action==='legacy_voice')return 0;
  return null;
 }
 switch(action){
  case 'legacy_mode':camera.switchMode(args[0],args[1]);return null;
  case 'modern_mode':camera.switchMode(args[0]);return null;
  case 'legacy_ready':case 'modern_ready':return camera.isReady();
  case 'legacy_read':return camera.readLegacy(args[0]);
  case 'legacy_led':camera.lamp=!!args[0];return null;
  case 'legacy_voice':return Number(camera.voice!==0&&camera.voice===args[0]);
  case 'modern_read':return camera.readTarget(args[0],args[1],{byId:args[2]});
  case 'modern_text':return camera.readTarget(args[0],null,{byId:args[1],text:true});
  default:throw Error('Неизвестная операция камеры.');
 }
}
