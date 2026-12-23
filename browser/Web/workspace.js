// The guest database is unchanged. Account caches are separate and have no implicit guest import.
// The future authenticated client must bind every request to the signed-in user on the server.
import {repository as guest,pack,unpack} from './projects.js';
export const kinds=['robomost','roboforma'];
const validate=d=>{
 if(!d || !kinds.includes(d.kind)||typeof d.name!=='string'||!d.name.trim()||
    !/^[a-zA-Z0-9_-]{1,128}$/.test(d.id)||typeof d.id!=='string')throw Error('invalid_document')
};
async function encode(d){
 validate(d);
 return d.kind==='robomost'?pack(d):new Blob([JSON.stringify(d.payload)],{type:'application/json'})
}
async function decode(row){
 validate(row);
 if(!(row.file instanceof Blob)||row.file.size>134217728)throw Error('invalid_file');
 const payload=row.kind==='robomost'?await unpack(row.file):JSON.parse(await row.file.text());
 if(!payload||typeof payload!=='object'||Array.isArray(payload))throw Error('invalid_file');
 return {schema:1,id:row.id,name:row.name,kind:row.kind,payload,modified:row.modified}
}
function accountStore(subject){
 const open=new Promise((yes,no)=>{
  const req=indexedDB.open('RoboMostAccount-'+encodeURIComponent(subject),1);
  req.onupgradeneeded=()=>req.result.createObjectStore('records',{keyPath:'id'});
  req.onsuccess=()=>yes(req.result);req.onerror=()=>no(req.error)
 });
 async function access(id,fn){
  const db=await open;
  return new Promise((yes,no)=>{
   const tx=db.transaction('records',id?'readwrite':'readonly'),store=tx.objectStore('records');
   const r=id?store.get(id):store.getAll();let result,err;
   r.onsuccess=()=>{
    try{result=fn(r.result,store)}catch(e){err=e;tx.abort()}
   };
   tx.oncomplete=()=>yes(result);tx.onabort=()=>no(err||tx.error)
  })
 }
 return {all:()=>access(null,x=>x),change:access,close:async()=>{(await open).close()}}
}
// api.access() => {subject,storage}; api.list() => complete metadata INCLUDING tombstones.
// api.read(id,version) => Blob; api.commit({id,kind,name,base,operation,deleted,file}) => {version}.
// base is an opaque server revision, operation is idempotent. Reject stale writes with code 'conflict'.
export function workspace(session,api){
 if(!session)return guest;
 const subject=session.subject;
 if(!subject || typeof subject!=='string'||!api)throw Error('no_session');
 const store=accountStore(subject);let closed=false,syncing=null;
 function check(){if(closed)throw Error('signed_out')}
 async function edit(doc,deleted){
  check();validate(doc);
  const copy=structuredClone(doc);
  return store.change(copy.id,(old,s)=>{
   check();
   if((old?.revision??0)!==copy.revision||old?.deleted||deleted&&!old)throw Error('conflict');
   copy.revision++;copy.modified=Date.now();
   s.put({id:copy.id,revision:copy.revision,doc:deleted?null:copy,deleted,kind:copy.kind,name:copy.name,
          base:old?.base??null,operation:crypto.randomUUID()});
   return copy
  })
 }
 async function sync(){
  check();
  const access=await api.access();check();
  if(access.subject!==subject)throw Error('account_changed');
  if(access.storage!==true)return {status:'subscription_required'};
  const changes=await api.list();check();
  const remote=new Map(changes.map(r=>[r.id,r]));
  const conflicts=new Set();let sent=0,received=0;
  for(const item of await store.all()){
   check();
   if(!item.operation)continue;
   const {id,kind,name,base,operation,deleted}=item;
   const file=deleted?null:await encode(item.doc);check();
   try{
    const reply=await api.commit({id,kind,name,base,operation,deleted,file});check();
    if(!reply?.version)throw Error('missing_revision');
    await store.change(id,(latest,s)=>{
     check();if(latest.base!==base)throw Error('conflict');
     latest.base=reply.version;
     if(latest.operation===operation)latest.operation=null; // local edit while uploading stays dirty
     s.put(latest)
    });
    remote.delete(id);sent++
   }catch(e){if(e.code!=='conflict'&&e.message!=='conflict')throw e;conflicts.add(id)}
  }
  for(const r of remote.values()){
   check();validate(r);
   if(!r.version)throw Error('missing_revision');
   if(conflicts.has(r.id))continue;
   const before=await store.change(r.id,x=>x);
   if(before?.base===r.version)continue;
   if(before?.operation){conflicts.add(r.id);continue}
   check();
   const doc=r.deleted?null:await decode({...r,file:await api.read(r.id,r.version)});
   await store.change(r.id,(cur,s)=>{
    check();
    if(cur?.operation||cur?.revision!==before?.revision){conflicts.add(r.id);return}
    const revision=(cur?.revision||0)+1;
    if(doc)doc.revision=revision;
    s.put({id:r.id,revision,doc,deleted:!!r.deleted,name:r.name,kind:r.kind,base:r.version,operation:null});received++
   })
  }
  return {status:conflicts.size?'conflict':'ok',conflicts:[...conflicts],sent,received}
 }
 return {
  list:async()=>{check();const rows=await store.all();check();return rows.filter(r=>!r.deleted).map(r=>r.doc).sort((a,b)=>b.modified-a.modified)},
  write:doc=>edit(doc,false),remove:doc=>edit(doc,true),
  sync:()=>syncing??=(sync().finally(()=>{syncing=null})),
  close:()=>{closed=true;return store.close()}
 }
}
// Single selection point. Account sign-in and the transport are deliberately absent in dev.1.
export const repository=workspace(null);
