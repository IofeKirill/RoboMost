
export function cameraCard({id,x,z,type,value,width=.11,flat=false,heading=-Math.PI/2}){
 return {id,kind:'wall',x,z,heading,mass:0,color:'#f3f2eb',material:'matte',
  size:flat?[width,.004,width]:[width,width,.004],vision:{type,value,flat}};
}

export function visionPractice(blankField){
 const field=blankField();
 field.title='Камера · линия и карточки';
 field.presetId="vision-practice";
 field.bounds=[-1.4,-.8,3.8,1.6];
 field.start=[-.9,0,0];
 field.shapes=[
  {id:'road',kind:'line',points:[[-1.25,0],[2.1,0]],width:.025,stroke:'#151515',lineCap:'butt'},
  {id:'red-sample',kind:'rectangle',points:[[-.26,.23],[-.10,.39]],width:0,stroke:'#e33e40',fill:'#e33e40'},
  {id:'green-sample',kind:'rectangle',points:[[.01,.23],[.17,.39]],width:0,stroke:'#259750',fill:'#259750'},
  {id:'blue-sample',kind:'rectangle',points:[[.28,.23],[.44,.39]],width:0,stroke:'#3a64d6',fill:'#3a64d6'}
 ];
 field.objects=[
  cameraCard({id:'qr-target',x:.33,z:-.27,type:'qrcode',value:'42',width:.12}),
  cameraCard({id:'tag-target',x:.62,z:-.34,type:'apriltag',value:'7',width:.12}),
  cameraCard({id:'flat-target',x:.89,z:.32,type:'apriltag',value:'3',width:.12,flat:true,heading:0})
 ];
 return field;
}
