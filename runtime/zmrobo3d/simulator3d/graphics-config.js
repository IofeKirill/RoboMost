'use strict';
// Rendering preferences belong to this computer, never to a robot/project.
const PRESETS={
 economy:{shadows:'off',detail:'low',resolution:.5,antialias:false,grain:false,reflections:false,fps:30,grid:false,sensors:false},
 balanced:{shadows:'off',detail:'full',resolution:.75,antialias:true,grain:true,reflections:false,fps:60,grid:false,sensors:true},
 high:{shadows:'high',detail:'full',resolution:1,antialias:true,grain:true,reflections:true,fps:60,grid:false,sensors:true}
};
const DEFAULT_GRAPHICS={preset:'balanced',...PRESETS.balanced};
function sanitizeGraphicsSettings(input={}){
 if(!input||typeof input!=='object'||Array.isArray(input))input={};
 const out={...DEFAULT_GRAPHICS};
 for(const [key,values]of Object.entries({preset:['economy','balanced','high','custom'],shadows:['off','low','high'],detail:['low','medium','full'],resolution:[.5,.75,1],fps:[30,60]}))if(values.includes(input[key]))out[key]=input[key];
 for(const key of ['antialias','grain','reflections','grid','sensors'])if(typeof input[key]==='boolean')out[key]=input[key];
 return out;
}
module.exports={GRAPHICS_PRESETS:PRESETS,DEFAULT_GRAPHICS,sanitizeGraphicsSettings};
