window.rmLibrary={get:()=>JSON.parse(projectFile(project)),scene:async()=>{
 needParts(project);const m=clone(project);await prepare(m.items);
 const frame=robotFrame(m);let bytes=modelGLB(m,frame);if(bytes.length>15000000)bytes=modelGLB(m,frame,true);
 return simState(frame,bytes)
},load:async data=>{registerCustom(data.custom);await openModel(validate(structuredClone(data)))},dirty:()=>dirty,saved:()=>{dirty=false}};
if(window.parent!==window) document.querySelector('header a.brand').addEventListener('click',event=>{event.preventDefault();parent.document.querySelector('#home').click()})
