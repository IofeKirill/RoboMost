// RoboFinist 7.0 (07.12.2026), sections 3, 4.1 and 4.2. All lengths in metres.
// One deterministic layout is used for preview, physics, save/reload and 2D.
function rallyV7(id,seed,settings={}) {
    const level=['rallyCircle','rallyEight','rallyHard','rallyExtreme'].indexOf(id);
    if(level<0) throw Error('Unknown rally course');
    let state=(seed>>>0)^Math.imul(level+1,0x85ebca6b);
    const rnd=()=>{
        let v=state=(state+0x6d2b79f5)|0;
        v=Math.imul(v^(v>>>15),v|1);
        v^=v+Math.imul(v^(v>>>7),v|61);
        return ((v^(v>>>14))>>>0)/4294967296;
    };
    const between=(a,b)=>a+(b-a)*rnd();
    const shuffle=a=>{for(let i=a.length-1;i>0;i--){const j=Math.floor(rnd()*(i+1));[a[i],a[j]]=[a[j],a[i]];}return a;};
    const sub=(a,b)=>[a[0]-b[0],a[1]-b[1]], len=a=>Math.hypot(...a);
    const unit=a=>a.map(x=>x/len(a)), shift=(a,b,t)=>a.map((x,i)=>x+t*b[i]);
    const normal=([x,z])=>[-z,x], dot=(a,b)=>a[0]*b[0]+a[1]*b[1], pi=Math.PI;
    const obstacles=['none','all'].includes(settings.obstacles)?settings.obstacles:'random';
    const final=settings.stage==='final', direction=['cw','ccw'].includes(settings.direction)?settings.direction:'auto';
    const toss=rnd();
    const sign=(direction==='auto'?toss<.5:direction==='cw')?1:-1;
    const width=between(1.13,1.92), half=width/2, line=between(.012,.049);
    const clear=obstacles==='none'||(obstacles==='random'&&rnd()<.12);
    const crossing=level===1&&!clear&&!settings.flat;
    // Keep at least 3.2 m clear on either side of the finish for either grid.
    const left=between(7.5,8.9), right=level===1?between(13.6,15.2):between(7.6,9.3);
    const h=level===1?between(9.4,11):level===0?between(7.5,10):between(15.6,18.3), crossX=between(6.75,7.25);
    let path=[[-left,0],[right,0]];
    if(crossing) {
        const top=between(7.8,10);
        path.push([right,h],[crossX,h],[crossX,-top],[-left,-top]);
    } else if(level===0) path.push([right,h],[-left,h]);
    else if(level===1){
        // A flattened double loop with a clear neck for obstacle-free runs.
        path.push([right,h],[6,h],[6,4.4],[1,4.4],[1,h],[-left,h]);
    } else {
        const w=between(2.25,2.65), d=between(5.4,h-6.0);
        if(level===3 || rnd()<.5){
            const side=between(4.6,5.4);
            path[1]=[right+side,0];
            path.push([right+side,4.6],[right,4.6]);
        }
        path.push([right,h],[w,h],[w,d],[-w,d],[-w,h],[-left,h]);
        if(level===3)path.push([-left,h-4.6],[-left-4.6,h-4.6],[-left-4.6,0]);
    }
    // Eliminate collinear vertices on the start straight.
    if(level===3){path.shift();path.unshift(path.pop());}
    const rails=[], centres=[], spans=[], objects=[], features=[];
    const board=.026, baseHeight=between(.165,.212);
    const push=(kind,pos,size,heading,color,extra={})=>{
        const item={kind,id:'r7-'+objects.length,x:pos[0],z:pos[1],size,heading,color,mass:0,...extra};
        objects.push(item);return item;
    };
    const corner=path.map((p,i)=>{
        const incoming=unit(sub(p,path.at(i-1))), outgoing=unit(sub(path[(i+1)%path.length],p));
        const radius=between(1.52,2.08), a=shift(p,incoming,-radius), b=shift(p,outgoing,radius);
        const center=shift(a,outgoing,radius), angle=Math.atan2(a[1]-center[1],a[0]-center[0]);
        const turn=dot(normal(incoming),outgoing);
        if(Math.abs(Math.abs(turn)-1)>1e-6)throw Error('Bad corner');
        return {a,b,center,angle,turn,radius};
    });
    const deck=between(.254,.304), gap=deck-.036, rampLen=between(1.35,1.72), deckHalf=half+.105;
    function segment(a,b,height=baseHeight,baseY=0){
        const delta=sub(b,a), length=len(delta);
        if(length<.0001)return;
        rails.push([a,b]);
        push('wall',shift(a,delta,.5),[length+.003,height,board],-Math.atan2(delta[1],delta[0]),'#a9b5c2',{rail:true,baseY});
    }
    for(let i=0;i<corner.length;i++){
        const c=corner[i], start=corner.at(i-1).b, end=c.a, v=unit(sub(end,start)), n=normal(v);
        const distance=len(sub(end,start)), at=t=>shift(start,v,t);
        if(distance<.1)throw Error('Short straight');
        centres.push(start);
        if(i!==1){
            if(crossing && i===4){
                // Underpass. Reserve all space below the elevated section.
                const t=start[1];
                spans.push([start,v,t-half-.22],[at(t+half+.22),v,distance-t-half-.22]);
            } else spans.push([start,v,distance]);
        }
        for(const side of [-1,1]){
            const offset=side*(half+board/2), edge=t=>shift(at(t),n,offset);
            if(crossing && i===1){
                const x=crossX-start[0], lo=x-deckHalf, hi=x+deckHalf;
                segment(edge(0),edge(lo-rampLen));
                segment(edge(lo-rampLen),edge(lo),baseHeight+deck);
                segment(edge(lo),edge(hi),baseHeight,deck);
                segment(edge(hi),edge(hi+rampLen),baseHeight+deck);
                segment(edge(hi+rampLen),edge(distance));
            } else segment(edge(0),edge(distance));
        }
        // Concentric arcs keep the inner and outer boards the same distance apart.
        for(let j=0;j<=10;j++){
            const angle=c.angle+c.turn*j*pi/20, radial=[Math.cos(angle),Math.sin(angle)];
            const p=shift(c.center,radial,c.radius);
            centres.push(p);
            if(j)for(const side of [-1,1]){
                const r=c.radius+side*(half+board/2), prev=angle-c.turn*pi/20;
                segment(shift(c.center,[Math.cos(prev),Math.sin(prev)],r),shift(c.center,radial,r));
            }
        }
        centres.pop();
    }
    function bridge(p,v,under=false){
        const a=-Math.atan2(v[1],v[0]);
        push('platform',p,[deckHalf*2,.036,width],a,'#fafafa',{baseY:gap,surface:true,bridge:true});
        for(const side of [-1,1]){
            push('ramp',shift(p,v,side*(deckHalf+rampLen/2)),[rampLen,deck,width],a+(side>0?pi:0),'#fafafa',{surface:true,rallyRamp:true});
            if(!under)push('wall',shift(p,normal(v),side*(half+.014)),[2*(rampLen+deckHalf),deck+baseHeight,.026],a,'#a9b5c2',{rail:true});
        }
        features.push({kind:'bridge',p,v,deck,rampLen,length:2*(rampLen+deckHalf)});
        if(under)features.push({kind:'tunnel',p,v:normal(v),gap,length:width});
    }
    if(crossing)bridge([crossX,0],[1,0],true);
    const available=shuffle(spans.filter(s=>s[2]>.5));
    function reserve(length) {
        const suitable=available.filter(s=>s[2]>=length+.24);
        if(!suitable.length)return null;
        const chosen=suitable.sort((a,b)=>b[2]-a[2])[0];
        available.splice(available.indexOf(chosen),1);
        const [start,v,dist]=chosen, t=between(.12,dist-length-.12);
        if(t>.65)available.push([start,v,t]);
        const rest=dist-t-length;
        if(rest>.65)available.push([shift(start,v,t+length),v,rest]);
        return [shift(start,v,t+length/2),v];
    }
    const kinds=crossing?['stones','brick','bump']:['bridge','tunnel','stones','brick','bump'];
    let selected=clear?[]:obstacles==='all'?kinds:shuffle(kinds.slice()).slice(0,1+Math.floor(rnd()*kinds.length));
    if(!clear && obstacles==='random' && level>1 && rnd()<.6)selected.push(rnd()<.5?'bump':'brick');
    const sizes={bridge:2*(rampLen+deckHalf),stones:2.25,tunnel:between(.9,1.42),brick:.48,bump:.76};
    for(const kind of selected.sort((a,b)=>sizes[b]-sizes[a])){
        const length=sizes[kind], space=reserve(length);
        if(!space) {
            if(obstacles==='all')throw Error('Insufficient space');
            continue;
        }
        const [p,v]=space,n=normal(v), a=-Math.atan2(v[1],v[0]);
        if(kind==='bridge'){bridge(p,v);continue;}
        if(kind==='tunnel'){
            push('wall',p,[length,.036,width],a,'#414857',{baseY:gap,tunnel:true});
            features.push({kind,p,v,length,gap});
        }else if(kind==='brick'){
            const q=shift(p,n,between(-.34,.34)*width);
            for(const side of [-1,1])push('wall',shift(q,v,side*.0325),[.065,.25,.12],a,'#ac5137',{brick:true});
            features.push({kind,p:q,v,length:.13});
        }else if(kind==='stones'){
            const spacing=between(.8,.975), w=width*between(.32,.47), first=rnd()<.5?1:-1;
            for(let j=-1;j<=1;j++){
                const q=shift(shift(p,v,spacing*j),n,(j===0?-first:first)*(half-w/2));
                const count=Math.ceil(w/.125);
                for(let k=0;k<count;k++)for(let col=-1;col<=1;col++){
                    const pt=shift(shift(q,v,col*.1),n,(k+.5-count/2)*w/count);
                    push('rock',pt,[.1,between(.016,.034),w/count*.98],a,'#615a54',{shapeSeed:(rnd()*4294967295)>>>0});
                }
                features.push({kind,p:q,v,width:w,length:.30});
            }
        }else{
            const count=1+Math.floor(rnd()*3);
            for(let j=0;j<count;j++){
                const q=shift(p,v,(j-(count-1)/2)*.24), length=between(.096,.104);
                push('hill',q,[length,between(.0205,.0295),width],a,'#535968',{bump:true,surface:true});
                features.push({kind,p:q,v,length});
            }
        }
    }
    const xs=path.map(p=>p[0]), zs=path.map(p=>p[1]),pad=half+.55;
    const bounds=[Math.min(...xs)-pad,Math.min(...zs)-pad,Math.max(...xs)-Math.min(...xs)+pad*2,Math.max(...zs)-Math.min(...zs)+pad*2];
    const starts=Array.from({length:final?6:1},(_,i)=>[-sign*i*.5,final?sign*(i%2?1:-1)*width*.24:0,sign===1?0:pi]);
    const split=centres.findIndex((p,i)=>p[0]>0 && centres.at(i-1)[0]<0 && Math.abs(p[1])<1e-7);
    if(split<0)throw Error('No start straight');
    const ring=centres.slice(split).concat(centres.slice(0,split));
    if(sign<0)ring.reverse();
    const centerline=[[0,0],...ring,[0,0]];
    const shapes=[{id:'shape-0',kind:'line',points:[[0,-half],[0,half]],stroke:'#e12626',width:line,lineCap:'butt',fill:null}];
    for(const f of features)if(f.kind==='bump'){
        const n=normal(f.v);
        shapes.push({id:'bump-'+shapes.length,kind:'line',points:[shift(f.p,n,-half),shift(f.p,n,half)],stroke:'#535968',width:f.length,lineCap:'butt',fill:null});
    }
    // Check clearances at 10 cm intervals along the entire loop. A crossing
    // has two different floor heights. Exclude only the opposite level.
    const wallDistance=(p,[a,b])=>{
        const d=sub(b,a), t=Math.min(1,Math.max(0,dot(sub(p,a),d)/dot(d,d)));
        return len(sub(p,shift(a,d,t)));
    };
    if(crossing) {
        const lower=objects.filter(o=>o.rail && Math.abs(o.x-crossX)<half+.06 && Math.abs(o.z)<3 && Math.abs(Math.sin(o.heading))>.99);
        if(lower.length!==2 || lower.some(o=>o.size[1]>=gap) || deckHalf<half+board)
            throw Error('Rally crossing clearance');
    }
    for(const f of features) {
        // Test a 40 cm wide passage on either side of solid obstacles.
        if(f.kind==='brick'||f.kind==='stones'){
            const blocked=f.kind==='brick' ? .12 : f.width;
            if(width-blocked < (f.kind==='brick' ? .82 : .41))throw Error('Insufficient free width');
        }
        if(f.kind==='tunnel' && f.gap<.21)throw Error('Tunnel clearance');
    }
    if(objects.length>512 || Math.max(bounds[2],bounds[3])>40)throw Error('Rally size');
    for(let i=1;i<centerline.length;i++){
        const p=centerline[i-1],d=sub(centerline[i],p),steps=Math.ceil(len(d)/.10);
        for(let k=0;k<steps;k++){
            const q=shift(p,d,k/steps);
            if(crossing && Math.abs(q[0]-crossX)<half+1 && Math.abs(q[1])<half+1)continue;
            if(rails.some(([a,b])=>Math.abs(q[0]-a[0])<Math.abs(b[0]-a[0])+half &&
                Math.abs(q[1]-a[1])<Math.abs(b[1]-a[1])+half && wallDistance(q,[a,b])<half-.025))throw Error('Blocked corridor');
        }
    }
    if(features.some(f=>Math.abs(f.p[1])<half&&Math.abs(f.p[0])<3.25+f.length/2))throw Error('Blocked start');
    return {version:1,presetId:id,seed:seed>>>0, family:'rally',courseGeometryVersion:2,surfaceLayoutVersion:1,
        rallyGeometryVersion:7,title:['Ралли · круг','Ралли · восьмёрка','Ралли · сложная','Ралли · очень сложная'][level],
        bounds,shapes,objects,guides:[],background:null,start:starts[0].slice(),starts,
        rally:{width,sign,line,features,centerline,rails,stage:final?'final':'qualifying',direction,obstacles,limit:final?600:180}};
}
// A new qualifying run draws only the direction, never a new course.
function rallyAttempt(field,toss) {
    const rules=field?.rally;
    if(field?.rallyGeometryVersion!==7 || rules?.stage!=='qualifying' ||
       rules.direction!=='auto' || field.manualStarts?.[0])return;
    const sign=toss<.5?1:-1;
    if(sign===rules.sign)return;
    rules.sign=sign;
    rules.centerline.reverse();
    field.start[2]=sign>0 ? 0 : Math.PI;
    if(field.starts?.[0])field.starts[0][2]=field.start[2];
}
rallyV7.attempt=rallyAttempt;

// Convex transverse bump. Rendering, ray tests and contacts use the same hull.
function rallyBumpHull(x,y,z) {
  const edge=Array.from({length:13},(_,i)=>{const u=i/6-1;return [u*x,y*(1-2*u*u)];});
  const n=edge.length, vertices=[...edge.map(([a,b])=>[a,b,-z]),...edge.map(([a,b])=>[a,b,z])];
  const faces=[edge.map((_,i)=>i),edge.map((_,i)=>2*n-i-1)];
  for(let i=0;i<n;i++){const j=(i+1)%n;faces.push([i,i+n,j+n,j]);}
  return {vertices,faces};
}

// The native 2D field uses millimetres. Judge coordinates are in centimetres.
// A flat double loop avoids routing two collidable roads across each other.
function nativeRally(id,seed) {
    const d=rallyV7(id,seed,{flat:true});
    const {rails,features,width,line,sign,centerline}=d.rally;
    const [x0,z0,w,h]=d.bounds;
    const mm=p=>[(p[0]-x0)*1000,(p[1]-z0)*1000];
    const cm=p=>mm(p).map(n=>n/10);
    const [x,y]=mm([0,0]);
    const items=[{type:'line',points:d.shapes[0].points.map(mm),color:'#e12626',stroke:'#e12626',
        strokeWidth:line*1000,lineCap:'butt',guide:false,fill:'#00000000'}];
    for(const [a,b] of rails){
        const [x,y]=mm(a),[x2,y2]=mm(b);
        items.push({type:'wall',x,y,x2,y2,strokeWidth:26,color:'#a9b5c2'});
    }
    for(const f of features){
        const across=f.width??width;
        const [x,y]=mm(f.p),l=f.length*1000;
        const a=[x-f.v[0]*l/2,y-f.v[1]*l/2],b=[x+f.v[0]*l/2,y+f.v[1]*l/2];
        if(f.kind==='brick')items.push({type:'wall',x:a[0],y:a[1],x2:b[0],y2:b[1],strokeWidth:120,color:'#ac5137'});
        else {
            const color=({stones:'#686058',bump:'#535968',bridge:'#e4e9ec',tunnel:'#94a1ac'})[f.kind];
            items.push({type:'line',points:[a,b],strokeWidth:across*1000,color,stroke:color,guide:f.kind!=='bump',fill:'#00000000',lineCap:'butt'});
        }
    }
    const zone=(id,name,x,y,w,h)=>items.push({type:'zone',id,name,kind:'rectangle',x:x-w/2,y:y-h/2,
        width:w,height:h,color:'#347db0',visible:false,role:''});
    zone('check-start-0','Старт',x-sign*300,y,800,width*1000);
    zone('check-finish','Финиш',x,y,600,width*1000);
    const route=[],controlZones=[];
    let path=0;
    for(let i=1;i<centerline.length-1;i++){
        const point=centerline[i],last=centerline[i-1];
        path+=Math.hypot(point[0]-last[0],point[1]-last[1]);
        if(path<1.6)continue;
        const radius=width*50+6, [cx,cy]=cm(point);
        const key='check-route-'+route.length;
        controlZones.push({id:key,routeIndex:route.length});
        zone(key,'Контроль '+(route.length+1),cx*10,cy*10,radius*20,radius*20);
        route.push([cx,cy,radius]);path=0;
    }
    const description='Пройди полный круг по коридору за 3 минуты. Старт и финиш на красной линии. На плоском поле рельеф показан разметкой. Для проезда по эстакаде или под ней выбери 3D.';
    const title=d.title;
    const courseRules={type:id,car:true,rallyVersion:7,halfWidth:width*50,limit:180,maxWidth:40,maxSize:50,strictSize:true,
        centerline:centerline.map(cm),route,controlZones,sign,seed,title,description,coordinateTranslationCm:cm([0,0]),
        zoneBindings:{starts:['check-start-0'],finish:'check-finish'},checking:{version:1,enabled:true,automatic:true,finishZone:'check-finish'},
        regulation:{source:'Ралли по коридору, версия 7.0 от 07.12.2026',checkedBefore:true,checkedAfter:true}};
    return {format:'ev3-studio-field',version:1,id,title,description,width:Math.ceil(w*1000),height:Math.ceil(h*1000),
        items,seed,nativeTranslationMm:[x,y],startPosition:[x-sign*(300+line*500),y,sign<0?180:0],courseRules,
        task:{kind:id,title,limitSeconds:180,description,finishZone:'check-finish',note:'РобоФинист 7.0'}};
}
if(require.main===module){
    const [id,key]=process.argv.slice(2);
    if(!/^rally(Circle|Eight|Hard|Extreme)$/.test(id)||!/^\d{1,9}$/.test(key))process.exit(2);
    process.stdout.write(JSON.stringify(nativeRally(id,Number(key))));
}
module.exports=nativeRally;
