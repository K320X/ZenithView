// Offline only. Exercise the exact embedded JS with an in-memory phone.
// No native USB service, credentials, personal files or external dependencies.
'use strict';
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const assert=require('node:assert/strict');
const vm=require('node:vm');
const source=file=>fs.readFileSync(path.join(__dirname,'..','tools','iphone_music',file),'utf8');
const sandboxRequire=name=>{
   if(name==='node:net'||name==='node:tls')return Object.freeze({});
   assert.ok(['node:fs','node:path','node:crypto'].includes(name));
   return require(name);
};
const plist=vm.compileFunction(source('Usb.cjs')+'\nreturn {encode,decodePlist};',['require'])(sandboxRequire);
let connections=0;
const files=vm.compileFunction(source('Files.cjs')+'\nreturn {transfer,execute,deviceId,tags};',['require','connectAfc'])(
    sandboxRequire,async identify=>{connections++;identify('OTHER-PHONE');throw Error('wrong-device guard missing')});
const apple='/iTunes_Control/Music';
const dir=()=>({st_ifmt:'S_IFDIR'});
function wave(){
   const b=Buffer.alloc(192054);
   b.write('RIFF');b.writeUInt32LE(b.length-8,4);b.write('WAVEJUNK',8);
   b.writeUInt32LE(1,16);b.write('fmt ',22);b.writeUInt32LE(16,26);
   b.writeUInt16LE(1,30);b.writeUInt16LE(2,32);b.writeUInt32LE(48000,34);
   b.writeUInt32LE(192000,38);b.writeUInt16LE(4,42);b.writeUInt16LE(16,44);
   b.write('data',46);b.writeUInt32LE(b.length-54,50);
   return b;
}
function mp3Header(){
   const b=Buffer.alloc(192000);
   b.write('ID3');b[3]=3;b[9]=16;
   b.write('TIT2',10);b.writeUInt32BE(6,14);b[20]=3;b.write('Brisa',21);
   b.set([0xff,0xfb,0x90,0],26);
   return b;
}
let serial=0;
class Phone {
   data=new Map([['/iTunes_Control',dir()],[apple,dir()],[apple+'/F00',dir()]]);
   store(p,b){
      this.data.set(p,{st_ifmt:'S_IFREG',st_size:String(b.length),st_mtime:String(++serial),bytes:b});
   }
   async list(p){
      assert.ok(p===apple||p===apple+'/F00');
      if(this.unreadable)throw Error('unreadable');
      return [...this.data.keys()].filter(k=>path.posix.dirname(k)===p).map(k=>path.posix.basename(k));
   }
   async stat(p){return this.data.get(p)||null}
   async get(p,n,receive){
      assert.ok(p.startsWith(apple+'/F00/'));
      const b=this.data.get(p).bytes.subarray(0,n);
      this.reads=(this.reads||0)+1;
      for(let pos=0;pos<b.length;pos+=3149){
         receive(b.subarray(pos,pos+3149));
         if(this.interrupted)throw Error('interrupted');
      }
      if(this.mutate)this.data.get(p).bytes[49]^=1;
   }
}
async function run(tmp){
   const q={salt:'a'.repeat(64)};
   q.phone=files.deviceId(q.salt,'PHONE');
   const a=new Phone(),music=apple+'/F00/ABCD.MP3';
   a.store(music,mp3Header());
   a.store(apple+'/F00/Prueba.WAV',wave());
   a.store(apple+'/F00/Segunda.WaVe',wave());
   a.store(apple+'/F00/Otro.wav.tmp',wave());
   a.store('/ZenithView/Music/anterior.mp3',mp3Header());
   const go=(op,rest={})=>files.transfer(a,{...q,op,...rest});
   assert.equal(plist.decodePlist(plist.encode({Label:'M&N',Port:23})).Label,'M&N');
   assert.throws(()=>plist.decodePlist(Buffer.from('not a plist')));
   for(const op of ['add','remove','mkdir','rename','put','other']){
      const old={op,library:false,id:'1',confirm:'1'};
      await assert.rejects(files.execute({...q,...old}),/protected/);
      await assert.rejects(go(op,old),/protected/);
   }
   assert.equal(connections,0);
   await assert.rejects(files.execute({...q,op:'copy',id:'1'}),/wrong-device/);
   assert.equal(connections,1);
   const samples=[];
   const progress=(n,total)=>samples.push([n,total]);
   const visible=(await files.transfer(a,{...q,op:'list'},progress)).tracks;
   assert.deepEqual(samples,[[0,3],[1,3],[2,3],[3,3]]);
   assert.equal(visible.length,3);
   const mp3=visible.find(t=>t.name==='Brisa.mp3');
   assert.equal(mp3.title,'Brisa');
   const id=mp3.id,pc=path.join(tmp,'Copia.mp3');
   await assert.rejects(go('copy',{id,pc:path.join(tmp,'Error.wav')}),/destination/);
   a.mutate=true;
   await assert.rejects(go('copy',{id,pc}),/verification/);
   assert.ok(!fs.existsSync(pc));
   a.mutate=false;a.interrupted=true;
   await assert.rejects(go('copy',{id,pc}),/interrupted/);
   assert.ok(!fs.existsSync(pc));
   a.interrupted=false;
   for(const t of visible){
      const ext=path.extname(t.name);
      assert.ok(['.mp3','.wav','.wave'].includes(ext));
      assert.equal(t.title,path.parse(t.name).name);
      const output=path.join(tmp,t.name);
      a.reads=0;
      samples.length=0;
      const result=await files.transfer(a,{...q,op:'copy',id:t.id,pc:output},progress);
      assert.deepEqual(samples[0],[0,t.bytes*3]);
      assert.deepEqual(samples.at(-1),[t.bytes*3,t.bytes*3]);
      assert.ok(samples.length>3&&samples.every(([n,total],i)=>total===t.bytes*3&&(!i||n>samples[i-1][0])));
      assert.equal(result.result,'copied');
      assert.equal(a.reads,2);
      const data=ext==='.mp3'?mp3Header():wave();
      assert.deepEqual(fs.readFileSync(output),data);
      fs.writeFileSync(output,'previous file');
      await assert.rejects(go('copy',{id:t.id,pc:output}),{code:'EEXIST'});
      assert.equal(fs.readFileSync(output,'utf8'),'previous file');
   }
   assert.deepEqual(visible.map(t=>t.name).sort(),['Brisa.mp3','Prueba.wav','Segunda.wave']);
   a.store(music,mp3Header());
   await assert.rejects(go('copy',{id,pc}),/changed/);
   a.unreadable=true;
   await assert.rejects(go('list'),/unreadable/);
   a.unreadable=false;
   a.data.set(apple+'/F00',{st_ifmt:'S_IFLNK'});
   await assert.rejects(go('list'),/unsafe-folder/);
   a.data.delete(apple);
   await assert.rejects(go('list'),/library-unavailable/);
   assert.equal((await files.transfer(new Phone(),{...q,op:'list'})).tracks.length,0);
   assert.ok(!fs.readdirSync(tmp).some(n=>n.endsWith('.partial')));
   console.log('OK: download only, no upload/delete or private folder, MP3/WAV/WAVE, 2 reads, mismatches, collisions, changed device, unplug, stale selection and empty library.');
}
const tmp=fs.mkdtempSync(path.join(os.tmpdir(),'zv-music-'));
run(tmp).finally(()=>{
   for(const name of fs.readdirSync(tmp))fs.unlinkSync(path.join(tmp,name));
   fs.rmdirSync(tmp);
}).catch(e=>{console.error(e);process.exitCode=1});
