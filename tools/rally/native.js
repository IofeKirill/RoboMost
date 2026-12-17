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
