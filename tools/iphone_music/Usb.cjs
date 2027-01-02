'use strict';
const net = require('node:net');
const tls = require('node:tls');
const {X509Certificate} = require('node:crypto');
// Narrow XML plist dialect emitted by the Windows USB service. No external
// resolution, user-supplied tags, DTD processing, binary plists or pairing.
function encode(dict) {
   const esc=s=>s.replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;');
   let body='<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict>';
   for(const [key,value] of Object.entries(dict)){
      verify(typeof value==='string'||Number.isSafeInteger(value));
      body+='<key>'+esc(key)+'</key>'+(typeof value==='string'?
          '<string>'+esc(value)+'</string>':'<integer>'+value+'</integer>');
   }
   return Buffer.from(body+'</dict></plist>');
}
function decodePlist(buffer,nested=false){
   let xml=new TextDecoder('utf-8',{fatal:true}).decode(buffer).trim();
   xml=xml.replace(/^<\?xml[^?]*\?>\s*/,'').replace(/^<!DOCTYPE plist [^<>[\]]*>\s*/,'');
   verify(/^<plist version="1\.0">/.test(xml)&&xml.endsWith('</plist>'));
   let i=xml.indexOf('>')+1;
   function space(){while(i<xml.length&&/\s/.test(xml[i]))i++}
   function take(s){space();if(!xml.startsWith(s,i))return false;i+=s.length;return true}
   function scalar(kind){
      if(take('<'+kind+'/>'))return '';
      verify(take('<'+kind+'>'));
      let end=xml.indexOf('<',i);
      verify(end>=i);
      let value=xml.slice(i,end);
      i=end;
      verify(take('</'+kind+'>'));
      return value.replaceAll('&lt;','<').replaceAll('&gt;','>').replaceAll('&quot;','"')
                  .replaceAll('&apos;',"'").replaceAll('&amp;','&');
   }
   function next(depth){
      verify(depth<20);
      if(take('<true/>'))return true;
      if(take('<false/>'))return false;
      if(take('<array/>'))return [];
      if(take('<array>')){
         let list=[];
         while(!take('</array>'))list.push(next(depth+1));
         return list;
      }
      if(take('<dict/>'))return Object.create(null);
      if(take('<dict>')){
         let obj=Object.create(null);
         while(!take('</dict>')){
            const key=scalar('key');
            verify(!Object.hasOwn(obj,key));
            obj[key]=next(depth+1);
         }
         return obj;
      }
      if(xml.startsWith('<integer>',i)){
         const value=scalar('integer');
         verify(/^-?[0-9]+$/.test(value));
         return Number(value);
      }
      if(xml.startsWith('<data',i))return scalar('data').replace(/\s/g,'');
      if(xml.startsWith('<date>',i))return scalar('date');
      return scalar('string');
   }
   const result=next(0);
   verify(take('</plist>')&&i===xml.length);
   if(result.PairRecordData&&!nested)return decodePlistRecord(result.PairRecordData);
   if(result.DeviceList)return {USB:result.DeviceList.filter(d=>d.Properties.ConnectionType==='USB')
          .map(d=>[d.DeviceID,d.Properties.SerialNumber])};
   return result;
}
function decodePlistRecord(data){
   const b=Buffer.from(data,'base64');
   verify(b.length>0&&b.length<2**20);
   return decodePlist(b,true);
}
let stage="device-list";
function verify(v){if(!v)throw Error('invalid-reply')}
function open(){return new Promise((ok,fail)=>{
   const s=net.createConnection({host:'127.0.0.1',port:27015},()=>ok(s));
   s.on('error',fail);s.setTimeout(8000,()=>s.destroy(Error('timeout')));
})}
function read(s,n){
   verify(n>0&&n<=2**21);
   return new Promise((ok,fail)=>{
      const cleanup=()=>{s.off('readable',ready);s.off('close',ended);s.off('end',ended);s.off('error',err)};
      const err=()=>{cleanup();fail(Error('transport'))};
      const ended=()=>{cleanup();fail(Error('ended'))};
      function ready(){
         const b=s.read(n);
         if(b){cleanup();if(b.length===n)ok(b);else fail(Error('length'))}
      }
      if(s.destroyed||s.readableEnded)return ended();
      s.on('readable',ready);s.on('close',ended);s.on('end',ended);s.on('error',err);ready();
   })
}
async function rpc(socket,request,mux){
    const body=encode(request);
    const h=Buffer.alloc(mux?16:4);
    if(mux){[body.length+16,1,8,1].forEach((v,i)=>h.writeUInt32LE(v,4*i))}
    else h.writeUInt32BE(body.length);
    socket.write(Buffer.concat([h,body]));
    const header=await read(socket,h.length);
    if(mux)verify(header.readUInt32LE(8)===8 && header.readUInt32LE(12)===1);
    const len=mux?header.readUInt32LE()-16:header.readUInt32BE();
    const response=decodePlist(await read(socket,len));
    if(response.Error || response.Number){
        if(['DeviceLocked','PasswordProtected','InvalidHostID','PairingDialogResponsePending','ServiceProhibited','InvalidService'].includes(response.Error))stage+='-'+response.Error;
        throw Error('unavailable');
    }
    return response;
}
async function apple(request){
    const s=await open();
    try{return await rpc(s,{ProgName:"ZenithViewTrial",ClientVersionString:"ZenithViewTrial/1",kLibUSBMuxVersion:3,...request},true)}
    finally{s.destroy()}
}
function secure(socket,pair){
   // Authenticate to the already paired phone in memory. Only the trusted USB
   // endpoint is used. Do not start a pairing or change the list of trusted PCs.
   return new Promise((ok,fail)=>{
      const decode=k=>Buffer.from(pair[k],"base64");
      const expected=new X509Certificate(decode("DeviceCertificate"));
      const t=tls.connect({socket,ca:[expected.toString(),decode("RootCertificate")],allowPartialTrustChain:true,cert:decode("HostCertificate"),
         key:decode("HostPrivateKey"),rejectUnauthorized:true,minVersion:'TLSv1.2',
         checkServerIdentity:(_,peer)=>peer.raw.equals(expected.raw)?undefined:Error('wrong-device')},
         ()=>ok(t));
      t.on('error',e=>fail(Error('tls')));
   })
}
async function connectAfc(identify){
   const devices=await apple({MessageType:'ListDevices'});
   if(Array.isArray(devices.USB)&&devices.USB.length===0)throw Error('no-phone');
   if(!Array.isArray(devices.USB)||devices.USB.length!==1)throw Error('single-phone');
   const [[id,usb]]=devices.USB;
   verify(typeof usb==='string' && usb.length>8 && Number.isInteger(id));
   identify(usb);
   async function connect(port){
      verify(Number.isInteger(port)&&port>0&&port<65536);
      const s=await open();
      let reply=await rpc(s,{MessageType:'Connect',ProgName:"ZenithViewTrial",ClientVersionString:"ZenithViewTrial/1",kLibUSBMuxVersion:3,DeviceID:id,PortNumber:(port>>8)|((port&255)<<8)},true);
      verify(reply.Number===0);
      return s;
   }
   stage='existing-trust';
   let pair=await apple({MessageType:'ReadPairRecord',PairRecordID:usb});
   verify(pair.HostID&&pair.SystemBUID&&pair.DeviceCertificate&&pair.HostCertificate&&pair.HostPrivateKey);
   stage='open-session';
   let control=await connect(62078);
   const lockdown=request=>rpc(control,{Label:'ZenithViewTrial',...request},false);
   const session=await lockdown({Request:'StartSession',HostID:pair.HostID,SystemBUID:pair.SystemBUID});
   verify(session.SessionID && session.EnableSessionSSL);
   stage='authenticate';
   control=await secure(control,pair);
   stage='afc-service';
   let afc;
   try{
      const answer=await lockdown({Request:'StartService',Service:'com.apple.afc'});
      stage='afc-channel';
      afc=await connect(answer.Port);
      if(answer.EnableServiceSSL)afc=await secure(afc,pair);
   }finally{
      pair=null;
      try{await lockdown({Request:'StopSession',SessionID:session.SessionID})}catch{}
      control.destroy();
   }
   stage='files';
   let sequence=0;
   const u64=n=>{const b=Buffer.alloc(8);b.writeBigUInt64LE(BigInt(n));return b};
   const cstr=s=>Buffer.from(s+'\x00','utf8');
   async function request(op,head){
      const tag=sequence++;
      const h=Buffer.concat([Buffer.from('CFA6LPAA'),u64(40+head.length),u64(40+head.length),u64(tag),u64(op)]);
      afc.write(Buffer.concat([h,head]));
      const resp=await read(afc,40);
      verify(resp.subarray(0,8).toString()==='CFA6LPAA' && Number(resp.readBigUInt64LE(24))===tag);
      const n=Number(resp.readBigUInt64LE(8))-40,type=Number(resp.readBigUInt64LE(32));
      verify(n>=0 && n<=2**21 && [1,2,14].includes(type));
      const data=n===0?Buffer.alloc(0):await read(afc,n);
      if(type===1)verify(n>=8);
      return {type,data,code:type===1?Number(data.readBigUInt64LE()):0};
   }
   function expect(r,type){
      if(r.code){const e=Error('status');e.afc=r.code;throw e}
      verify(r.type===type);return r.data;
   }
   const fields=b=>b.toString('utf8').split('\x00');
   async function list(dir){
      return fields(expect(await request(3,cstr(dir)),2)).filter(k=>k!==''&&k!=='.'&&k!=='..');
   }
   async function stat(p){
      const r=await request(10,cstr(p));
      if(r.code===8)return null;
      const a=fields(expect(r,2));const info=Object.create(null);
      for(let i=0;i+1<a.length;i+=2)info[a[i]]=a[i+1];
      return info;
   }
   return {
      stat,list,close:()=>afc.destroy(),
      async get(p,size,accept){
         // AFC_FOPEN_RDONLY is the only mode available to the music reader.
         const h=expect(await request(13,Buffer.concat([u64(1),cstr(p)])),14);
         verify(h.length===8);
         try{
            while(size>0){
               const n=Math.min(64*1024,size);
               const b=expect(await request(15,Buffer.concat([h,u64(n)])),2);
               verify(b.length>0&&b.length<=n);accept(b);size-=b.length;
            }
         }finally{expect(await request(20,h),1)}
      }
   };
}
