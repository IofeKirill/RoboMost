import {preset} from './field.js';
const zm=b=>['E6','M6','E7'].includes(b);
const motor=v=>/^[A-H]$/i.test(v)?v.toUpperCase().charCodeAt(0)-64:Number(v);
export function inspectPorts(p,board){
 const maxM=board==='E7'?8:4,maxP=board==='M6'?5:8;
 const robot=p.scene.robots.find(r=>r.id===(p.selected2D??p.original?.project.activeRobot))||p.scene.robots[0];
 const warnings=new Set();
 const inspect=(sensor,n)=>{if(n>(sensor?maxP:maxM))warnings.add((sensor?'P':'M')+n)};
 for(const device of robot.sensors||[])inspect(true,+device.port);
 for(const d of robot.motorDevices||[])inspect(false,motor(d.port));
 for(const k of ['leftPort','rightPort'])inspect(false,motor(robot[k]));
 for(const [,type,n] of (p.code||'').matchAll(/\b(Motor|Sensor)(?:\s+|\.\w+\s*\(\s*)([1-8])\b/gi))inspect(type.toLowerCase()==='sensor',+n);
 return {robot,warnings:[...warnings],maxM,maxP}
}
export async function switchModel(p,board,upload=false){
 if(!zm(p.controller)||!zm(board))return false;
 if(board===p.controller)return true;
 const {robot,warnings,maxM,maxP}=inspectPorts(p,board);
 const old=p.controller;
 let prompt=upload?'Выбран блок '+board+'. Переключить программу с '+old+' на '+board+' для загрузки?':'Сменить контроллер программы с '+old+' на '+board+'?';
 prompt+='\n\nТекст программы сохранится. Проверь команды и порты. Доступны M1–M'+maxM+' и P1–P'+maxP+'.';
 if(warnings.length)prompt+='\nНедоступные порты в настройках или коде — '+warnings.join(', ')+'. Проверь настройки модели. В симуляторе для недоступных датчиков будут выбраны свободные порты. Номера в коде останутся без изменений.';
 if(p.scene3D)prompt+='\nПрежняя сцена 3D сохранится в проекте для '+old+'. Для '+board+' откроется отдельная сцена.';
 if(p.visual)prompt+='\nПроверь команды и параметры блоков после смены контроллера.';
 if(['cpp','c'].includes(p.kind))prompt+='\nПри загрузке программа будет собрана заново.';
 if(!confirm(prompt))return false;
 const def=(await preset(p.field,board)).robots[0];
 const history=p.boardScenes??={};
 history[old]={robot:structuredClone(robot),scene3D:p.scene3D,modelId:p.modelId,boundId:p.boundId,slotPrograms:p.slotPrograms};
 p.boundId=history[board]?.boundId;p.slotPrograms=history[board]?.slotPrograms;
 const next=structuredClone(history[board]?.robot||def);
 if(!history[board]){
  for(const k of ['leftPort','rightPort','reverseRight','motorTypes','motorReverse'])
   if(robot[k]!=null&&(!k.endsWith('Port')||motor(robot[k])<=maxM))next[k]=structuredClone(robot[k]);
  if(next.leftPort===next.rightPort)next.rightPort=next.leftPort==='C'?'A':'C';
  if(robot.motorDevices)next.motorDevices=robot.motorDevices.filter(d=>!(motor(d.port)>maxM));
  if(robot.sensors?.length){
   const keep=robot.sensors.filter(d=>+d.port<=maxP);
   const free=Array.from({length:maxP},(_,i)=>i+1).filter(n=>!keep.some(d=>+d.port===n));
   next.sensors=robot.sensors.map(d=>({...d,controller:board,port:+d.port<=maxP?d.port:free.shift()})).filter(d=>d.port!=null)
  }
 }
 for(const k of ['id','x','y','angle','cells'])if(robot[k]!=null)next[k]=structuredClone(robot[k]);
 p.scene.robots[p.scene.robots.indexOf(robot)]=next;
 p.controller=board;p.scene3D=history[board]?.scene3D;p.modelId=history[board]?.modelId;
 delete history[board];p.retargeted=true;p.fieldEdited=true;
 if(p.visual){
  p.visual.controller=board;
  for(const key of ['robot','devices','deviceConfiguration'])if(p.visual[key]?.controller===old)p.visual[key].controller=board
 }
 return true
}
