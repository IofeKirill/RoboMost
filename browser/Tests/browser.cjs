// Optional developer tests. Run with Playwright while the preview is running on port 8120.
const {chromium}=require('playwright');
const path=require('node:path');
process.chdir(path.join(__dirname,'..'));
(async()=>{
 const options=process.env.RM_CHROMIUM?{executablePath:process.env.RM_CHROMIUM}:{};
 const browser=await chromium.launch(options);
 try{
  for(const name of ['retarget','discovery','full','drive','usb','all']){
   const p=await browser.newPage({viewport:{width:1460,height:910}});
   let failure;
   p.on('dialog',async d=>d.accept());
   p.on('pageerror',e=>{failure=e});
   try{
    await require('./'+name+'.cjs')(p,ms=>p.waitForTimeout(ms),'http://127.0.0.1:8120/');
    if(failure)throw failure;
    console.log('PASS',name)
   }finally{await p.close()}
  }
 }finally{await browser.close()}
})().catch(err=>{console.error(err);process.exitCode=1})
