/*
 * RoboForma 0.1.4, embedded document adapter. This script runs after app/ui.js.
 * All persistence, destination selection and confirmation belong to the host.
 * No arbitrary JavaScript, filesystem paths or network URLs are accepted.
 */
(() => {
 'use strict';
 const bus=window.RoboMostNative;
 if(!bus?.embedded)return;
 const session=new URLSearchParams(location.search).get('robomostSession');
 if(!session||!/^[a-zA-Z0-9_-]{1,96}$/.test(session))return;
 const post=(type,data={})=>bus.send({type:'rf.'+type,v:1,...data});
 const failCode=code=>{throw Object.assign(new Error(code),{rfCode:code})};
 let busy=false,lastSnapshot=null,sequence=0,connected=false;
 const status=()=>({dirty:!!dirty,rendering:!!window.RFStudio?.hasPending(),
   unsavedImages:!!window.RFStudio?.unsaved(),parts:project.items.length,
   title:fieldText(project,'title'),controller:project.robot.controller});
 const maxSource=32*1024*1024;
 function documentText(){
  if(drag||held||beltDraft)failCode('EDITING');
  const text=projectFile(project);
  if(text.length>maxSource||utf(text).length>maxSource)failCode('SOURCE_LIMIT');
  return text
 }
 function snapshot(){
  const source=documentText();
  lastSnapshot={revision:++sequence,source};
  return {...lastSnapshot}
 }
 // Avoid a shared "last project" and feedback loops between embedded pages.
 window.formaReplaced=()=>{if(connected)post('replaced')};
 window.formaChanged=()=>{if(connected)queueMicrotask(()=>post('changed',status()))};
 window.formaSaveRequest=()=>{if(connected)post('saveRequested',status())};
 window.formaLastRequest=()=>{if(connected)post('lastRequested',status())};
 async function handle(msg){
  switch(msg.op){
   case 'status':return status();
   case 'settings':
    if($('dialog').open)failCode('DIALOG_OPEN');
    if(typeof msg.light==='boolean')prefs.light=msg.light;
    if(typeof msg.blue==='boolean')prefs.blue=msg.blue;
    if(['ru','be','en','kk','zh-Hans'].includes(msg.language))uiLanguage(msg.language,false);
    updateColors();
    return {language:RFText.code,light:!!prefs.light,blue:!!prefs.blue};
   case 'load':{
    if($('dialog').open||drag||held||beltDraft)failCode('EDITING');
    if(dirty&&msg.discard!==true)failCode('UNSAVED');
    const before=projectFile(project);
    let next;
    if(msg.source===null){
     const c=msg.controller;
     const brand=['E6','E7','M6'].includes(c)?'z':['IQ1','IQ2'].includes(c)?'v':'l';
     next=fresh(brand==='l'?'45544-1':'',undefined,brand);
     if(['E6','E7','M6','EV3','NXT','SPIKE','IQ1','IQ2','UNO'].includes(c))next.robot.controller=c;
    }
    else{
     if(typeof msg.source!=='string')failCode('BAD_SOURCE');
     if(msg.source.length>maxSource||utf(msg.source).length>maxSource)failCode('SOURCE_LIMIT');
     const data=JSON.parse(msg.source);
     if(data?.format!=='RoboForma'||data.version!==1)failCode('BAD_SOURCE');
     registerCustom(data.custom);next=validate(data)
    }
    await prepare([...next.items,...cableRows(next),...(next.wires?.length?[{id:'55804'}]:[])]);
    if(projectFile(project)!==before||drag||held||beltDraft||$('dialog').open)failCode('STALE');
    replaceProject(next,false);lastSnapshot=null;
    return status()
   }
   case 'snapshot':return snapshot();
   case 'ack':{
    if(!lastSnapshot||msg.revision!==lastSnapshot.revision||documentText()!==lastSnapshot.source)failCode('STALE');
    dirty=false;lastSnapshot=null;chromeUI();
    if($('dialog').open&&$('modal').querySelector('[data-act=savefirst]'))$('dialog').close();
    return status()
   }
   case 'build':{
    const source=documentText();
    if(!project.items.length)failCode('EMPTY');
    const m=clone(project);
    await prepare(m.items);
    const frame=robotFrame(m);
    let bytes=modelGLB(m,frame);
    if(bytes.length>15000000)bytes=modelGLB(m,frame,true);
    if(bytes.length>15000000)failCode('GLB_LIMIT');
    const scene=simState(frame,bytes);
    if(source!==documentText())failCode('STALE');
    lastSnapshot={revision:++sequence,source};
    return {revision:sequence,source,options:scene.options.participants[0].options,
      glb:scene.robotAssets['robot-asset-1'],warnings:frame.d.warnings}
   }
   default:failCode('UNKNOWN_OPERATION')
  }
 }
 // Push at most one chunk until the native file chooser/writer confirms it.
 let fileReply=null, queue=Promise.resolve();
 function sendFileStep(type,data){
  return new Promise(resolve=>{fileReply=resolve;post(type,data)})
 }
 window.formaExport=(name,blob)=>queue=queue.then(async()=>{
  if(!await sendFileStep('fileStart',{name,size:blob.size}))return false;
  for(let offset=0,i=0;offset<blob.size;offset+=524288,i++){
   const bytes=new Uint8Array(await blob.slice(offset,offset+524288).arrayBuffer());
   if(!await sendFileStep('fileChunk',{index:i,data:b64(bytes)}))return false;
  }
  return await sendFileStep('fileEnd',{});
 }).catch(e=>{post('fileCancel',{});notify(String(e));return false});
 async function receive(msg){
  if(msg?.type==='rf.fileReply'&&msg.documentSession===session){
    const cb=fileReply;fileReply=null;cb?.(msg.ok===true);return;
  }
  if(msg?.type!=='rf.request'||msg.v!==1||msg.documentSession!==session||
     !Number.isSafeInteger(msg.id)||msg.id<1)return;
  const answer=data=>post('reply',{id:msg.id,...data});
  if(busy){answer({ok:false,code:'BUSY'});return}
  busy=true;
  try{
   const result=await handle(msg);
   if(utf(JSON.stringify(result)).length>62*1024*1024)failCode('MESSAGE_LIMIT');
   answer({ok:true,result})
  }catch(e){answer({ok:false,code:e.rfCode||'INVALID',detail:String(e.message||'').slice(0,320)})}
  finally{busy=false}
 }
 window.formaBoot.then(()=>{
  connected=true;bus.onMessage(receive);post('ready',{...status(),version:'0.1.4'})
 },()=>post('error',{code:'BOOT'}))
})();
