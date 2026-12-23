// Only same-origin static resources. Never cache an account, project or compiler response.
const cacheName='robomost-web-2.0.1-r1';
self.addEventListener('install',e=>e.waitUntil((async()=>{
 const store=await caches.open(cacheName);
 const paths=await (await fetch('./offline-files.json',{cache:'no-store'})).json();
 for(let i=0;i<paths.length;i+=8)await store.addAll(paths.slice(i,i+8));
 await self.skipWaiting();
})()));
self.addEventListener('activate',e=>e.waitUntil((async()=>{
 for(const key of await caches.keys())if(key.startsWith('robomost-web-')&&key!==cacheName)await caches.delete(key);
 await self.clients.claim();
})()));
self.addEventListener('fetch',ev=>{
 const req=ev.request,u=new URL(req.url);
 if(req.method!=='GET'||u.origin!==location.origin||!u.pathname.startsWith('/robomost/web/')||/^\/robomost\/web\/(?:account|compile)(?:\/|$)/.test(u.pathname)||req.headers.has('range'))return;
 ev.respondWith((async()=>{
  const cache=await caches.open(cacheName);
  try{
   const res=await fetch(req);
   if(res.status===200&&res.type==='basic'&&!res.redirected&&!u.search&&!res.headers.get('Cache-Control')?.includes('no-store')){
    try{await cache.put(req,res.clone())}catch{}
   }
   return res
  }catch(err){
   const hit=await cache.match(req,{ignoreSearch:true});
   if(hit)return hit;
   throw err
  }
 })());
});
