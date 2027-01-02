// The WPF executable sends its embedded worker and one base64 request through
// stdin. Neither device identifiers nor paths appear in the command line.
function finish(value) {
   process.stdout.write(JSON.stringify(value),()=>process.exit(0));
}
function failure(e){
   const safe=['no-phone','single-phone','wrong-device','changed','protected','verification','size',
      'destination','library-unavailable','unsafe-folder','invalid-name','too-many'];
   if(safe.includes(e.message))return e.message;
   if(e.code==='EEXIST')return 'exists-pc';
   if(e.code==='ENOSPC')return 'full';
   if(['EPERM','EACCES','ENOENT','EMLINK','ENOTSUP','EXDEV'].includes(e.code))return 'destination';
   if(stage==='existing-trust'||stage==='authenticate')return 'trust';
   return 'usb';
}
process.on('uncaughtException',()=>finish({error:'usb'}));
process.on('unhandledRejection',()=>finish({error:'usb'}));
// Keep stdout as one result. Only counters travel on the private progress
// pipe, at most ten times per second plus start and completion.
let lastProgress=0;
function reportProgress(done,total){
   const now=Date.now();
   if(done>0&&done<total&&now-lastProgress<100)return;
   lastProgress=now;
   process.stderr.write('ZV '+done+' '+total+'\n');
}
execute(JSON.parse(Buffer.from(request64,'base64').toString('utf8')),reportProgress)
   .then(finish,e=>finish({error:failure(e)}));
