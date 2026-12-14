 'use strict';
const path=require('node:path');
const KEYS=['model','bodySize','wheelDiameter','motorType','wheels','reversed','sensors','cells','claw','wear','wheelDirt','deviceSettings','differential','controller','mecanum'];
function wheelDirt(value){
 if(!value||typeof value!=='object'||Array.isArray(value)||typeof value.enabled!=='boolean'||typeof value.rate!=='number'||!Number.isFinite(value.rate)||value.rate<0||value.rate>100)throw Error('Загрязнение колёс: включение и темп от 0 до 100%.');
 return {enabled:value.enabled,rate:value.rate};
}
function configuration(robot){const out=Object.fromEntries(KEYS.filter(k=>Object.hasOwn(robot,k)).map(k=>[k,structuredClone(robot[k]) ]));if(Object.hasOwn(out,'wheelDirt'))out.wheelDirt=wheelDirt(out.wheelDirt);return out;}
function diagram(project){
 if(project?.format!=='robomost-diagram'||project.version!==1||
    !Array.isArray(project.main?.nodes)||!Array.isArray(project.main?.edges)||!Array.isArray(project.functions))return false;
 if(['IQ1','IQ2'].includes(project.controller))return project.platform==='vex'&&project.language==='cpp'&&(!project.codeLanguage||project.codeLanguage==='cpp'||project.controller==='IQ2'&&project.codeLanguage==='python');
 if(project.controller==='EV3')return project.platform==='ev3'&&project.language==='cpp';
 return ['E6','M6','E7'].includes(project.controller)&&project.platform==='zmrobo'&&project.language==='python';
}
function vexBlocks(project){
 return project?.format==='robomost-blocks'&&project.platform==='vex'&&project.version===1&&project.language==='cpp'&&
   ['IQ1','IQ2'].includes(project.controller)&&typeof project.workspace?.xml==='string'&&
   (!project.codeLanguage||project.codeLanguage==='cpp'||project.controller==='IQ2'&&project.codeLanguage==='python');
}
function program(p){
 if(!p||typeof p.source!=='string'||Buffer.byteLength(p.source)>400000||typeof p.name!=='string'||p.name.length>160||/[\\/\0]/.test(p.name)||!['python','c','cpp','blocks','diagram'].includes(p.kind))throw Error('Некорректная программа в пакете (Python до 400 КБ).');
 const result={kind:p.kind,name:p.name,source:p.source};
 if(['c','cpp'].includes(p.kind)){
  result.controller=p.controller||'E6';
  if(!['E6','M6','E7'].includes(result.controller))throw Error('Выбери контроллер ZMROBO.');
 }
 if(p.kind==='blocks'){
  const q=p.project;
  const zmrobo=q?.format==='zmrobo-blocks'&&q.version===1&&['E6','M6','E7'].includes(q.controller)&&q.workspace&&typeof q.workspace==='object';
  if(!(zmrobo||vexBlocks(q))||Buffer.byteLength(JSON.stringify(q))>2000000)throw Error('Некорректный исходный проект блоков.');
  result.project=structuredClone(q);result.controller=q.controller;
 }
 if(p.kind==='diagram'){
  const q=p.project;
  if(!diagram(q)||!['zmrobo','vex'].includes(q.platform)||Buffer.byteLength(JSON.stringify(q))>2000000)throw Error('Некорректная блок-схема ZMROBO.');
  result.project=structuredClone(q);result.controller=q.controller;
 }
 return result;
}
function envelope(data,format){if(!data||data.format!==format||data.version!==1)throw Error('Неверный формат или версия файла.');return data;}
function parse(bytes,format,limit=12000000){if(bytes.length>limit)throw Error('Файл слишком большой.');return envelope(JSON.parse(bytes.toString('utf8')),format);}
function snapshot(p){
 const kind=p.project?.format==='robomost-diagram'?'diagram':p.project?'blocks':['c','cpp'].includes(p.kind)?p.kind:'python';
 const name=path.basename(p.name||p.filename).replace(/\.py$/i,{diagram:'.rmdiagram',blocks:'.zmblocks',c:'.c',cpp:'.cpp',python:'.py'}[kind]);
 return program({kind,name,controller:p.controller,source:p.source,...(p.project?{project:p.project}:{})});
}
function encode(data,limit){const bytes=Buffer.from(JSON.stringify(data,null,2));if(bytes.length>limit)throw Error('Файл проекта или участника слишком большой.');return bytes;}
module.exports={configuration,diagram,vexBlocks,program,envelope,parse,snapshot,encode};
