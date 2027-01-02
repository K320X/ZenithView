// The phone is read-only. Derive every source path from its USB music directory.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const music='/iTunes_Control/Music';
const limit=512*1024*1024;
const sha=()=>crypto.createHash('sha256');
const nonce=()=>crypto.randomBytes(16).toString('hex');
function requireThat(value,reason='changed'){if(!value)throw Error(reason)}
const libraryAudio=/\.(mp3|wav|wave)$/i;
const idFor=(salt,...fields)=>crypto.createHmac('sha256',salt).update(JSON.stringify(fields)).digest('hex');
const deviceId=(salt,serial)=>idFor(salt,'usb',serial);
const clean=s=>s.replace(/[\x00-\x1f\x7f\u202a-\u202e\u2066-\u2069]/g,'').trim().slice(0,200);
function safeName(raw){
   let s=clean(raw).normalize('NFC').replace(/[<>:"/\\|?*]/g,'_').replace(/^[. ]+|[. ]+$/g,'');
   while(Buffer.byteLength(s)>136)s=Array.from(s).slice(0,-1).join('');
   if(!s||/^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\..*)?$/i.test(s))s='Audio '+s;
   return s.trim();
}
function tagSize(b,offset){
   let n=0;
   for(let i=offset;i<offset+4;i++){if(b[i]>127)return -1;n=n*128+b[i]}
   return n;
}
function tags(b){
   const out={};
   if(b.length<10||b.toString('latin1',0,3)!=='ID3'||![3,4].includes(b[3])||(b[5]&0xc0))return out;
   const end=Math.min(b.length,10+tagSize(b,6));
   for(let p=10;p+10<=end;){
      const id=b.toString('latin1',p,p+4);
      const n=b[3]===4?tagSize(b,p+4):b.readUInt32BE(p+4);
      if(!/^[A-Z0-9]{4}$/.test(id)||n<1||p+10+n>end)break;
      if((id==='TIT2'||id==='TPE1')&&n<=4096&&b[p+9]===0){
         let v=b.subarray(p+11,p+10+n),mode=b[p+10];
         if(mode===2||(mode===1&&v[0]===254&&v[1]===255)){
            if(v.length%2)break;
            v=Buffer.from(v).swap16();
         }
         if(mode<=3)out[id]=clean(v.toString(['latin1','utf16le','utf16le','utf8'][mode]).split('\0')[0]);
      }
      p+=10+n;
   }
   return out;
}
async function directory(a,p){
   const s=await a.stat(p);
   if(!s)return false;
   requireThat(s.st_ifmt==='S_IFDIR','unsafe-folder');
   return true;
}
function row(q,p,stat){
   const bytes=Number(stat?.st_size);
   requireThat(stat?.st_ifmt==='S_IFREG'&&Number.isSafeInteger(bytes)&&bytes>=0&&stat.st_mtime);
   const name=path.posix.basename(p);
   const parsed=libraryAudio.exec(name);
   requireThat(parsed);
   const id=idFor(q.salt,q.phone,p,bytes,stat.st_ino,stat.st_mtime);
   const ext=parsed[0].toLowerCase();
   return {id,p,bytes,ext,name:name.slice(0,-ext.length)};
}
async function inventory(a,q){
   requireThat(await directory(a,'/iTunes_Control')&&await directory(a,music),'library-unavailable');
   const dirs=[music];
   const tracks=[];
   for(const dir of dirs){
      for(const name of await a.list(dir)){
         requireThat(!/[\/\\\0\ufffd]/.test(name),'invalid-name');
         const p=dir+'/'+name;
         if(dir===music&&/^[fF]\d{1,4}$/.test(name)){
            requireThat(dirs.length<=2048&&await directory(a,p),'changed');
            dirs.push(p);
         }else if(libraryAudio.test(name)){
            requireThat(tracks.length<50000,'too-many');
            tracks.push(row(q,p,await a.stat(p)));
         }
      }
   }
   return tracks;
}
async function view(a,r){
   const parts=[];
   if(r.ext==='.mp3')await a.get(r.p,Math.min(r.bytes,32768),b=>parts.push(b));
   const t=tags(Buffer.concat(parts));
   const title=t.TIT2||clean(r.name);
   return {id:r.id,title,artist:t.TPE1||'',bytes:r.bytes,name:safeName(title)+r.ext};
}
async function recheck(a,q,r){
   requireThat(row(q,r.p,await a.stat(r.p)).id===r.id);
}
async function remoteHash(a,p,size,consume){
   const hash=sha();let length=0;
   await a.get(p,size,b=>{hash.update(b);length+=b.length;if(consume)consume(b)});
   requireThat(length===size,'verification');
   return hash.digest('hex');
}
function* chunks(fd,size){
   let offset=0;
   const buf=Buffer.alloc(64*1024);
   while(offset<size){
      const read=fs.readSync(fd,buf,0,Math.min(size-offset,buf.length),offset);
      requireThat(read>0,'changed');
      offset+=read;
      yield buf.subarray(0,read);
   }
}
function localHash(fd,size,advance){
   const h=sha();
   for(const b of chunks(fd,size)){h.update(b);advance(b)}
   requireThat(fs.fstatSync(fd).size===size,'changed');
   return h.digest('hex');
}
async function download(a,q,r,progress){
   requireThat(r.bytes>0&&r.bytes<=limit,'size');
   requireThat(path.isAbsolute(q.pc)&&path.extname(q.pc).toLowerCase()===r.ext,'destination');
   const temp=path.join(path.dirname(q.pc),'.zv-'+nonce()+'.partial');
   const fd=fs.openSync(temp,'wx+');
   try{
      try{
         // One download, one local verification, one USB verification.
         let done=0;
         const total=3*r.bytes;
         const advance=b=>{done+=b.length;if(done<total)progress(done,total)};
         progress(0,total);
         const hash=await remoteHash(a,r.p,r.bytes,b=>{
            requireThat(fs.writeSync(fd,b)===b.length,'destination');advance(b);
         });
         fs.fsyncSync(fd);
         requireThat(localHash(fd,r.bytes,advance)===hash,'verification');
         await recheck(a,q,r);
         requireThat(hash===await remoteHash(a,r.p,r.bytes,advance),'verification');
         await recheck(a,q,r);
      }finally{fs.closeSync(fd)}
      // Linking on the same volume publishes the verified bytes atomically.
      // Windows refuses an occupied target. Never rename over a user's file.
      fs.linkSync(temp,q.pc);
      progress(3*r.bytes,3*r.bytes);
      return {result:'copied',bytes:r.bytes};
   }finally{fs.unlinkSync(temp)}
}
function checkOperation(q){
   requireThat(q.op==='list'||q.op==='copy','protected');
}
async function transfer(a,q,progress=()=>{}){
   checkOperation(q);
   const rows=await inventory(a,q);
   if(q.op==='list'){
      const tracks=[];
      if(rows.length)progress(0,rows.length);
      for(const r of rows){
         tracks.push(await view(a,r));progress(tracks.length,rows.length);
      }
      return {result:'list',phone:q.phone,tracks};
   }
   const r=rows.find(item=>item.id===q.id);
   requireThat(r,'changed');
   return download(a,q,r,progress);
}
async function execute(q,progress){
   checkOperation(q);
   requireThat(/^[a-f0-9]{64}$/.test(q.salt),'request');
   const a=await connectAfc(usb=>{
      const token=deviceId(q.salt,usb);
      requireThat(q.op==='list'&&!q.phone||token===q.phone,'wrong-device');
      q.phone=token;
   });
   try{return await transfer(a,q,progress)}
   finally{a.close()}
}
