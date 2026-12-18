/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
(() => {
  'use strict';
  const SLOTS=8,DISK_SLOTS=16,CAPACITY=446464,REGION=466944,HEADER=512,RATE=32000,CHUNK_FRAMES=320,CHUNK_BYTES=228,MAX_FILE=32*1024*1024;
  const MAX_FRAMES=Math.floor((REGION-HEADER)/CHUNK_BYTES)*CHUNK_FRAMES;
  const check=(ok,message)=>{if(!ok)throw Error(message);};
  const crcZero=new Uint8Array(8);
  const crc=data=>{
    let value=FM1Web.crc32(data.subarray(0,12));
    value=FM1Web.crc32(crcZero.subarray(0,Math.max(0,Math.min(8,data.length-12))),value);
    return FM1Web.crc32(data.subarray(20),value);
  };
  function read(data) {
    check(data instanceof Uint8Array&&data.length>=HEADER&&data.length<=REGION,'Invalid sample bank length');
    const v=new DataView(data.buffer,data.byteOffset,data.byteLength);
    check(v.getUint32(0,true)===0x53314d46&&v.getUint32(4,true)===1&&v.getUint32(8,true)===data.length&&
      v.getUint32(16,true)===0&&v.getUint32(20,true)===RATE&&v.getUint32(24,true)===0&&v.getUint32(28,true)===0,'Invalid sample bank format');
    check(v.getUint32(12,true)===crc(data),'Sample bank verification failed');
    check(data.slice(480,512).every(b=>b===0),'Invalid reserved sample bank fields');
    let next=HEADER;const entries=[];
    for(let i=0;i<DISK_SLOTS;i++){
      const at=32+i*28,offset=v.getUint32(at,true),frames=v.getUint32(at+4,true),bytes=v.getUint32(at+8,true);
      const name=data.slice(at+12,at+28);
      check(offset===next&&frames<=MAX_FRAMES&&bytes===Math.ceil(frames/CHUNK_FRAMES)*CHUNK_BYTES&&bytes<=data.length-next&&name[15]===0&&
        name.every(b=>b===0||(b>=32&&b<=126)),'Sample slot '+(i+1)+' is invalid');
      for(let p=offset;p<offset+bytes;p+=CHUNK_BYTES)check(v.getUint32(p,true)===0x5a144501,'Invalid SEA5 block');
      entries.push({name:String.fromCharCode(...name).replace(/\0.*$/s,''),frames,data:data.slice(offset,offset+bytes)});next+=bytes;
    }
    check(next===data.length,'Sample bank contains extra data');
    check(entries.slice(SLOTS).every(s=>!s.frames&&!s.name),'Invalid sample bank format');
    return entries.slice(0,SLOTS);
  }
  function encodeBank(entries,capacity) {
    check(entries.length===SLOTS,'The sample bank must contain 8 slots');
    const size=HEADER+entries.reduce((n,s)=>n+s.data.length,0);check(size<=capacity,'Not enough sample space. Shorten audio or clear other slots');
    const data=new Uint8Array(size),v=new DataView(data.buffer);v.setUint32(0,0x53314d46,true);v.setUint32(4,1,true);
    v.setUint32(8,size,true);v.setUint32(20,RATE,true);let offset=HEADER;
    entries.forEach((s,i)=>{const at=32+i*28;v.setUint32(at,offset,true);v.setUint32(at+4,s.frames,true);v.setUint32(at+8,s.data.length,true);
      const name=s.name.replace(/[^\x20-\x7e]/g,'_').slice(0,15);data.set(Array.from(name,c=>c.charCodeAt(0)),at+12);data.set(s.data,offset);offset+=s.data.length;});
    for(let i=SLOTS;i<DISK_SLOTS;i++)v.setUint32(32+i*28,offset,true);
    v.setUint32(12,crc(data),true);read(data);return data;
  }
  function pack(entries){return encodeBank(entries,CAPACITY);}
  function status(data){
    check(data instanceof Uint8Array&&data.length===9&&data[0]<=4,'Invalid sample status reply; the sample bank has not been written.');
    const view=new DataView(data.buffer,data.byteOffset,data.byteLength),size=view.getUint32(1,true);
    check(view.getUint32(5,true)===REGION&&(data[0]===2?size>=HEADER&&size<=REGION:size===0),'Sample storage information does not match; the sample bank has not been written.');
    return data[0];
  }
  async function ensure(workbench,factory,report=()=>{},progress=()=>{}){
    for(let attempt=0;attempt<10;attempt++){
      let info;
      try{info=await workbench.sampleInfo();}
      catch(error){if(attempt===9)throw error;await new Promise(resolve=>setTimeout(resolve,500));continue;}
      const state=status(info);
      if(state===2)return;
      if(state===0){
        const data=await factory();read(data);
        report('Initializing built-in samples. Keep USB and power connected…');
        await workbench.samplesWrite(data,progress);report('Built-in samples initialized.');return;
      }
      check(state!==3,'The device is writing samples. Wait for completion before retrying.');
      check(state!==4,'Sample storage could not be read or verified. Check the device before restoring the sample bank manually.');
      if(attempt<9)await new Promise(resolve=>setTimeout(resolve,500));
    }
    throw Error('Sample verification is still running. Check the sampler page shortly');
  }
  function wavInfo(data){
    check(data instanceof ArrayBuffer&&data.byteLength>=44&&data.byteLength<=MAX_FILE,'Choose a standard WAV file no larger than 32 MiB');
    const v=new DataView(data),tag=at=>String.fromCharCode(...new Uint8Array(data,at,4));
    check(tag(0)==='RIFF'&&tag(8)==='WAVE'&&v.getUint32(4,true)+8===data.byteLength,'The WAV file is incomplete or invalid');
    let format,bytes;
    for(let at=12;at<data.byteLength;){
      check(at+8<=data.byteLength,'The WAV file is incomplete or invalid');
      const size=v.getUint32(at+4,true),start=at+8,end=start+size;
      check(end<=data.byteLength,'The WAV file is incomplete or invalid');
      if(tag(at)==='fmt '){
        check(!format&&size>=16,'The WAV file is incomplete or invalid');
        let kind=v.getUint16(start,true);const channels=v.getUint16(start+2,true),rate=v.getUint32(start+4,true),align=v.getUint16(start+12,true),bits=v.getUint16(start+14,true);
        if(kind===0xfffe){
          check(size>=40&&v.getUint16(start+16,true)>=22&&v.getUint16(start+18,true)===bits&&
            [0,0,16,0,128,0,0,170,0,56,155,113].every((n,i)=>v.getUint8(start+28+i)===n),'Unsupported WAV encoding. Export PCM or 32-bit float WAV');
          kind=v.getUint32(start+24,true);
        }
        check((kind===1&&[8,16,24,32].includes(bits))||(kind===3&&bits===32),'Unsupported WAV encoding. Export PCM or 32-bit float WAV');
        check((channels===1||channels===2)&&rate>=8000&&rate<=192000,'WAV must be mono or stereo at 8–192 kHz');
        check(align===channels*bits/8&&v.getUint32(start+8,true)===rate*align,'The WAV file is incomplete or invalid');
        format={channels,rate,align,bits};
      }else if(tag(at)==='data'){check(bytes===undefined,'The WAV file is incomplete or invalid');bytes=size;}
      at=end+(size&1);
      check(at<=data.byteLength,'The WAV file is incomplete or invalid');
    }
    check(format&&bytes>0&&bytes%format.align===0,'The WAV file is incomplete or invalid');
    const duration=bytes/format.align/format.rate;
    check(duration<=120,'WAV source files can be up to 120 seconds. Trim the file before importing');
    return {...format,duration};
  }
  function availableFrames(entries,slot){
    check(Number.isInteger(slot)&&slot>=0&&slot<SLOTS,'Choose a valid sample slot');
    const used=HEADER+entries.reduce((sum,s,i)=>sum+(i===slot?0:s.data.length),0);
    return Math.max(0,Math.floor((CAPACITY-used)/CHUNK_BYTES)*CHUNK_FRAMES);
  }
  globalThis.FM1Samples={read,pack,crc,status,ensure,wavInfo,availableFrames,capacity:CAPACITY,slots:SLOTS};
  if(typeof document==='undefined')return;
  const $=id=>document.getElementById(id),setText=(node,value)=>{node.textContent=String(value??'');},say=s=>{setText($('sample-status'),s);};
  let entries,bank,decoded,audio,playing,worker,operation=0,busy=false,cancel,pendingAudio=false;
  function refresh(){
    const select=$('sample-slot'),old=select.value;select.replaceChildren();
    entries.forEach((s,i)=>{const o=document.createElement('option');o.value=i;setText(o,(i+1)+' · '+(s.name||'Empty slot')+' · '+(s.frames/RATE).toFixed(2)+' seconds');select.append(o);});
    select.value=old||'0';bank=encodeBank(entries,REGION);
    setText($('sample-space'),'Used '+((bank.length-HEADER)/1024).toFixed(1)+' / '+((CAPACITY-HEADER)/1024).toFixed(1)+' KiB; remaining: '+(Math.max(0,Math.floor((CAPACITY-bank.length)/CHUNK_BYTES))*CHUNK_FRAMES/RATE).toFixed(2)+' seconds (SEA5 estimate).');
    limits();
  }
  function limits(){if(entries)setText($('sample-limit'),'This slot can hold up to '+(availableFrames(entries,Number($('sample-slot').value))/RATE).toFixed(2)+' seconds. Writing imports the current selection.');}
  function enable(){for(const e of document.querySelectorAll('[data-sample]'))e.disabled=busy||!entries;
    for(const id of ['sample-audition','sample-replace','sample-name','sample-start','sample-end'])$(id).disabled=busy||!decoded;
    for(const id of ['sample-read','sample-write'])$(id).disabled||=!navigator.requestMIDIAccess||FM1Workbench.state().busy;
    setText($('sample-write'),pendingAudio?'Import selection and write to device':'Write device sample bank');$('sample-cancel').disabled=!cancel&&!playing;}
  document.addEventListener('fm1-device-state',enable);
  async function action(fn){if(busy)return;busy=true;progress(0);enable();try{await fn();}catch(e){say(e.message);}finally{busy=false;cancel=undefined;enable();}}
  const progress=value=>{$('sample-progress').value=Math.round(value*100);};
  function save(data,name){const u=URL.createObjectURL(new Blob([data])),a=document.createElement('a');a.href=u;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(u),1000);}
  function moduleBytes(){return FM1Web.assetBytes(FM1_SIMULATOR,2097152,'Browser engine verification failed');}
  async function factory(){const c=new WebAssembly.Instance(await WebAssembly.compile(await moduleBytes()),{}).exports;c._initialize();const at=c.sim_factory(),bytes=c.sim_factory_size();if(!at||!bytes)throw Error('Built-in sample loading failed');return new Uint8Array(c.memory.buffer,at,bytes).slice();}
  function encoderWorker(){
    onmessage=({data:m})=>{try{
      const c=new WebAssembly.Instance(new WebAssembly.Module(m.wasm),{}).exports;c._initialize();
      const input=c.sim_sample_alloc(m.pcm.length);if(!input)throw Error('Audio is too long or memory is insufficient');
      new Int16Array(c.memory.buffer,input,m.pcm.length).set(m.pcm);const p=c.sim_sample_encode(),n=c.sim_sample_bytes();
      if(!p||!n)throw Error('SEA5 encoding failed');const data=new Uint8Array(c.memory.buffer,p,n).slice();postMessage({data},[data.buffer]);
    }catch(e){postMessage({error:e.message});}};
  }
  async function encode(pcm){
    const wasm=await moduleBytes();
    return new Promise((resolve,reject)=>{
      const url=URL.createObjectURL(new Blob(['('+encoderWorker.toString()+')()'],{type:'text/javascript'}));
      try{worker=new Worker(url);}finally{URL.revokeObjectURL(url);}
      const token=++operation,done=(error,data)=>{if(token!==operation)return;++operation;clearTimeout(timer);worker?.terminate();worker=undefined;error?reject(Error(error)):resolve(data);};
      cancel={abort:()=>done('Encoding cancelled. The sample bank is unchanged')};enable();
      const timer=setTimeout(()=>done('Encoding timed out. Shorten the audio and retry'),120000);
      worker.onmessage=e=>done(e.data.error,e.data.data);worker.onerror=()=>done('Encoder worker failed');
      try{worker.postMessage({wasm,pcm},[wasm.buffer,pcm.buffer]);}catch(e){done(e.message);}
    });
  }
  function trim(){
    check(decoded,'Choose WAV audio first');const start=Number($('sample-start').value),end=Number($('sample-end').value);
    check(Number.isFinite(start)&&Number.isFinite(end)&&start>=0&&end>start&&end<=decoded.duration+0.0001,'Invalid trim start or end time');
    const first=Math.round(start*RATE),last=Math.min(decoded.length,Math.round(end*RATE)),n=last-first;
    check(n>0&&n<=MAX_FRAMES,'The selection exceeds the shared sample-bank capacity. Shorten it');
    check(n<=availableFrames(entries,Number($('sample-slot').value)),'Not enough space. Shorten the selection or clear other slots');return {first,n};
  }
  $('sample-wav').onchange=()=>action(async()=>{
    const f=$('sample-wav').files[0];$('sample-wav').value='';if(!f)return;
    decoded=undefined;pendingAudio=false;check(f.size<=MAX_FILE,'Audio files cannot exceed 32 MiB');
    const data=await f.arrayBuffer();wavInfo(data);
    const context=new OfflineAudioContext(1,1,RATE);
    try{decoded=await context.decodeAudioData(data);}catch{throw Error('Cannot decode WAV. Export PCM or 32-bit float WAV and retry');}
    pendingAudio=true;$('sample-start').value='0';$('sample-end').value=(Math.floor(Math.min(decoded.duration,availableFrames(entries,Number($('sample-slot').value))/RATE)*RATE)/RATE).toFixed(5);$('sample-name').value=f.name.replace(/\.wav$/i,'').replace(/[^\x20-\x7e]/g,'_').slice(0,15);
    say('WAV loaded; the device has not changed. Audition or trim it, then click Import selection and write to device.');
  });
  for(const id of ['sample-start','sample-end','sample-name','sample-slot'])$(id).addEventListener(id==='sample-slot'?'change':'input',()=>{pendingAudio=!!decoded;limits();enable();});
  $('sample-audition').onclick=()=>action(async()=>{
    const {first,n}=trim();if(!audio)audio=new AudioContext();
    let timer;try{await Promise.race([audio.resume(),new Promise((_,reject)=>{timer=setTimeout(()=>reject(Error('The browser did not enable audio. Editing is still available.')),2500);})]);}finally{clearTimeout(timer);}
    playing?.stop();
    const b=audio.createBuffer(1,n,RATE),p=b.getChannelData(0);for(let ch=0;ch<decoded.numberOfChannels;ch++){const src=decoded.getChannelData(ch);for(let i=0;i<n;i++)p[i]+=src[first+i]/decoded.numberOfChannels;}
    playing=audio.createBufferSource();playing.buffer=b;playing.connect(audio.destination);
    const source=playing;source.onended=()=>{source.disconnect();if(playing===source)playing=undefined;enable();};
    playing.start();say('Auditioning the trimmed mono audio.');
  });
  async function replaceSelected(){
    const {first,n}=trim(),slot=Number($('sample-slot').value),size=HEADER+entries.reduce((sum,s,i)=>sum+(i===slot?Math.ceil(n/CHUNK_FRAMES)*CHUNK_BYTES:s.data.length),0);
    check(size<=CAPACITY,'Not enough space. Shorten the selection or clear other slots');
    const channels=Array.from({length:decoded.numberOfChannels},(_,ch)=>decoded.getChannelData(ch)),pcm=new Int16Array(n);
    for(let i=0;i<n;i++){let v=0;for(let ch=0;ch<channels.length;ch++)v+=channels[ch][first+i]/channels.length;check(Number.isFinite(v),'WAV contains invalid audio values');pcm[i]=Math.max(-32768,Math.min(32767,Math.round(v*32768)));}
    say('Encoding sample audio…');const data=await encode(pcm);
    const next=entries.slice();next[slot]={name:$('sample-name').value||'SAMPLE',frames:n,data};pack(next);entries=next;pendingAudio=false;refresh();say('Replaced browser sample slot '+(slot+1)+'. Not written to device yet.');
  }
  $('sample-replace').onclick=()=>action(replaceSelected);
  $('sample-empty').onclick=()=>action(async()=>{const slot=Number($('sample-slot').value);if(!confirm('Clear browser sample slot '+(slot+1)+'? The device will not change until you write the bank.'))return;entries[slot]={name:'',frames:0,data:new Uint8Array()};decoded=undefined;pendingAudio=false;refresh();say('Browser sample slot cleared.');});
  $('sample-factory').onclick=()=>action(async()=>{if(!confirm('Replace the browser bank with 8 built-in sounds? The device will not change yet.'))return;entries=read(await factory());decoded=undefined;pendingAudio=false;refresh();say('Built-in samples loaded in the browser. Write them to the device to restore its bank.');});
  $('sample-read').onclick=()=>action(async()=>{say('Reading the complete device sample bank…');entries=read(await FM1Workbench.samplesRead(progress));decoded=undefined;pendingAudio=false;refresh();say('Device samples read. Export a backup before editing for easy recovery.');});
  $('sample-write').onclick=()=>action(async()=>{
    if(pendingAudio)trim();read(bank);if(!confirm('Write the entire 8-slot sample bank? Device playback will pause. If interrupted, rewrite the complete bank. Project slots stay unchanged.'))return;
    if(pendingAudio)await replaceSelected();
    cancel=new AbortController();enable();say('Writing and reading back the sample bank. Keep power and USB connected…');await FM1Workbench.samplesWrite(bank,progress,cancel.signal);say('Sample bank written and device read-back matched. Retrigger the matching slot in the Sampler engine; 808 is a separate synthesis engine.');
  });
  $('sample-sim').onclick=()=>action(async()=>{if(pendingAudio)await replaceSelected();await FM1SamplePreview(bank);say('Sent to the simulator. Select a sampler track to play.');});
  $('sample-export').onclick=()=>action(async()=>{if(pendingAudio)await replaceSelected();save(bank,'FM1-samples.fm1s');});
  $('sample-bank-file').onchange=()=>action(async()=>{const f=$('sample-bank-file').files[0];$('sample-bank-file').value='';if(!f)return;check(f.size<=REGION,'Sample bank is too large');entries=read(new Uint8Array(await f.arrayBuffer()));decoded=undefined;pendingAudio=false;refresh();say('Sample bank loaded in the browser; the device has not changed.');});
  $('sample-cancel').onclick=()=>{cancel?.abort();playing?.stop();playing=undefined;enable();};
  globalThis.FM1EnsureSamples=(workbench=FM1Workbench)=>ensure(workbench,factory,say,progress);
  action(async()=>{entries=read(await factory());refresh();say('Built-in browser sample bank loaded. Read the device bank before editing to keep existing custom samples.');});
})();
