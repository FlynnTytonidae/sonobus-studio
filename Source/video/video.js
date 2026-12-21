// SPDX-License-Identifier: GPL-3.0-or-later
'use strict';
const $=id=>document.getElementById(id);
const send=message=>window.SonoHost.postMessage(message);
const host=new EventTarget();
let screenRequest=null;
function phoneDisplay(height){
  if(!HTMLCanvasElement.prototype.captureStream) return Promise.reject(Error('Update Android System WebView to use screen capture.'));
  return new Promise((resolve,reject)=>{
    screenRequest={resolve,reject,canvas:document.createElement('canvas'),busy:false,active:false};
    send('screen-pick:'+height);
  });
}
function finishDisplay(reason){
  const req=screenRequest;
  screenRequest=null;
  if(!req)return;
  if(req.timeout)clearTimeout(req.timeout);
  if(!req.stream)req.reject(Error(reason||'Screen capture stopped.'));
  if(req.stream)req.stream.getTracks().forEach(t=>t.stop());
}
window.sonoMessage=d=>{
  if(d.kind==='screen-ready'){
    const req=screenRequest;
    if(!req){send('screen-end');return;}
    req.active=true;
    req.timeout=setTimeout(()=>{
      if(req===screenRequest && !req.stream){
        finishDisplay('No image from Android. Try another app or display.');
        send('screen-end');
      }
    },10000);
    window.sonoFrame();
  }else if(d.kind==='screen-error')finishDisplay(d.reason);
  else if(d.kind==='screen-stopped'){
    finishDisplay();
    if(sources.screen.stream)stop('screen');
  }else host.dispatchEvent(new MessageEvent('message',{data:d}));
};
window.sonoFrame=async()=>{
  const req=screenRequest;
  if(!req?.active||req.busy)return;
  req.busy=true;
  try{
    const response=await fetch('frame',{cache:'no-store'});
    if(!response.ok)return;
    const image=await createImageBitmap(await response.blob());
    try{
      if(req!==screenRequest)return;
      const canvas=req.canvas;
      if(canvas.width!==image.width || canvas.height!==image.height){
        canvas.width=image.width;canvas.height=image.height;
        if(req.stream)$('screenDetail').textContent=image.width+' × '+image.height;
      }
      canvas.getContext('2d',{alpha:false}).drawImage(image,0,0);
      if(!req.stream){
        req.stream=canvas.captureStream(15);
        clearTimeout(req.timeout);
        req.resolve(req.stream);
      }
      req.stream.getVideoTracks()[0]?.requestFrame?.();
    }finally{image.close();}
  }catch(e){
    if(req===screenRequest){
      finishDisplay('Android could not deliver this screen. Update Android System WebView and try again.');
      if(sources.screen.stream)stop('screen');else send('screen-end');
    }
  }finally{req.busy=false;}
};

const sources={camera:{},screen:{}};
let room=null, mixer={}, pendingAudio=false;
let selectedModeByUser=false, customLink='';
const defaultServer='wss.vdo.ninja';
const randomID=()=>Array.from(crypto.getRandomValues(new Uint8Array(12)),n=>n.toString(16).padStart(2,'0')).join('');
function note(msg,warn=false){$('info').textContent=msg;$('info').classList.toggle('warn',warn);}
function grid(){
  const tiles=$('tiles'), n=tiles.children.length;
  $('empty').hidden=!!n;
  tiles.classList.toggle('two',n>=2 && n<=4);
  tiles.classList.toggle('three',n>=5);
  tiles.classList.toggle('pinned',!!tiles.querySelector('.pin'));
}
function addTile(stream,label){
  const f=document.createElement('figure'),v=document.createElement('video'),cap=document.createElement('figcaption');
  v.muted=true;v.defaultMuted=true;v.autoplay=true;v.playsInline=true;
  v.srcObject=new MediaStream(stream.getVideoTracks());
  cap.textContent=label;
  f.append(v,cap);
  f.onclick=()=>{f.classList.toggle('pin');grid();};
  $('tiles').append(f);grid();
  return f;
}
function removeTile(f){if(f){f.firstChild.srcObject=null;f.remove();grid();}}
function disconnect(client){if(client)Promise.resolve(client.disconnect()).catch(()=>{});}
function paint(){
  const joined=!!room?.joined;
  $('lobby').hidden=!!room;
  $('hint').hidden=!!room;
  $('status').textContent=room?(joined?(room.only?'Viewing stream':'Room · '+room.name):'Connecting…'):'Local preview';
  $('status').title=$('status').textContent;
  $('status').className=joined?'on':'';
  $('leave').hidden=!room;
  $('copy').hidden=!joined;
  $('empty').querySelector('h1').textContent=joined?'Waiting for video':'Select a source below to preview video.';
  $('empty').querySelector('p').textContent=joined?'Tap a video to enlarge it.':'Create or join a room to send and receive video.';
  for(const [key,s] of Object.entries(sources)){
    const state=$(key+'State'), pick=$(key+'Pick'), start=$(key+'Send');
    state.textContent=s.live?'Live':s.client?'Starting':s.stream?'Preview':s.busy?'Picking':'Off';
    state.className=s.live?'live':s.stream?'on':'';
    pick.hidden=!!s.stream;
    pick.disabled=!!s.busy;
    $(key+'Stop').hidden=!s.stream;
    $(key+'Stop').textContent=s.live?(key==='camera'?'Stop camera':'Stop sharing'):'Stop';
    start.disabled=!s.stream || !!s.client || !joined || !!room.only;
    start.textContent=s.live?'Live':s.client?'Wait…':'Go live';
    start.title=!s.stream?'Preview a source first':!joined||room.only?'Join a video room to publish':s.live?'This source is live':'Send this video to the room';
    if(s.tile){
      s.tile.lastChild.textContent=(key==='camera'?'Camera':'Screen')+(s.live?' · LIVE':' · Preview');
      s.tile.lastChild.className=s.live?'live':'';
    }
  }
  $('cameras').disabled=!!sources.camera.busy || !!sources.camera.client;
  const track=sources.screen.stream?.getVideoTracks()[0];
  $('screenChoose').hidden=!!track;
  $('screenChoose').disabled=!!sources.screen.busy;
  $('screenName').hidden=!track;
  $('screenName').textContent=$('screenName').title=track?'Android screen':'Screen capture';
  const settings=track?.getSettings();
  $('screenDetail').textContent=settings?.width?settings.width+' × '+settings.height:'';
  $('screenDetail').title=$('screenDetail').textContent;
  audioUI();
}
function audioUI(){
  const existing=mixer.busy && !mixer.owned;
  const blocked=!!mixer.busy || pendingAudio;
  $('audioState').textContent=mixer.active?(mixer.muted?'Muted':!mixer.send?'Send off':mixer.group?'Sending':'Local only'):blocked?'Starting…':'Off';
  $('audioState').className=mixer.active && mixer.send && !mixer.muted?'on':'';
  $('apps').disabled=$('refresh').disabled=blocked;
  $('audio').disabled=!!existing || pendingAudio || (!mixer.owned && $('apps').value==='');
  $('withAudio').hidden=!!existing;
  $('external').hidden=!existing;
  $('audioToggle').hidden=!mixer.active || !sources.screen.live;
  $('route').hidden=!$('audioToggle').hidden;
  $('audioToggle').textContent=mixer.send?'Pause mixer send':'Enable mixer send';
  if(existing) $('apps').options[0].textContent='Mixer source';
  else $('apps').options[0].textContent='Select audio app';
  if(existing) $('apps').selectedIndex=0;
  $('audioHelp').textContent=existing?'Already active in Input Mixer. Stopping video leaves this source running.':
    mixer.owned?'Phone Audio follows this screen share. Stop sharing to end Phone Audio.':
    $('apps').value==='0'?'Captures eligible apps, even outside the selected screen. Sound starts when you go live.':
    $('apps').value ? 'Sound starts when you go live. The audio app can differ from the shared screen.' : '';
}
host.addEventListener('message',({data:d})=>{
  if(d.kind==='state'){
    if(mixer.owned && !d.owned || d.busy && !d.owned) $('audio').checked=false;
    if(pendingAudio && !d.busy && !d.owned) $('audio').checked=false;
    pendingAudio=false;
    const groupChanged=(mixer.group||'')!==(d.group||'');
    mixer=d;
    $('mode').options[1].disabled=!d.group;
    // Prefer the current SonoBus session on first open, but never overwrite
    // a deliberate New room or pasted link selection.
    if(!room && !selectedModeByUser && d.group) $('mode').value='group';
    if(!d.group && $('mode').value==='group'){
      $('mode').value='new';selectedModeByUser=false;
    }
    if(groupChanged || $('mode').value==='group') mode();
    audioUI();
  } else if(d.kind==='apps'){
    const select=$('apps'), previous=select.value;
    select.length=2;
    for(const app of d.items) select.add(new Option(app.name,String(app.id)));
    select.value=previous;
    if(select.selectedIndex<0){select.selectedIndex=0;$('audio').checked=false;}
    audioUI();
  } else if(d.kind==='unavailable'){
    pendingAudio=false;$('audio').checked=false;audioUI();
    note('Check microphone permission and choose an app that allows playback capture.',true);
  }
});
function shareAudio(){
  if(!sources.screen.live||mixer.busy||pendingAudio||!$('audio').checked||!$('apps').value)return;
  pendingAudio=true;send('audio:'+$('apps').value);audioUI();
}
$('audio').onchange=()=>{if($('audio').checked)shareAudio();else send('stop-audio');};
$('apps').onchange=()=>{if(!$('apps').value)$('audio').checked=false;audioUI();};
$('refresh').onclick=()=>send('apps');
$('audioToggle').onclick=()=>send('toggle-send');
function stop(key){
  const s=sources[key];
  sources[key]={};
  if(key==='screen'){
    finishDisplay();send('screen-end');pendingAudio=false;$('audio').checked=false;
  }

  s.stream?.getTracks().forEach(t=>t.stop());
  disconnect(s.client);removeTile(s.tile);paint();
  if(s.stream)note(key==='camera'?'Camera stopped.':'Screen capture stopped.');
}
async function cameras(){
  try{
    const list=(await navigator.mediaDevices.enumerateDevices()).filter(d=>d.kind==='videoinput'&&d.deviceId);
    const choice=$('cameras'),old=sources.camera.stream?.getVideoTracks()[0]?.getSettings().deviceId||choice.value;
    choice.length=3;
    for(const [i,d] of list.entries())choice.add(new Option(d.label||'Camera '+(i+1),d.deviceId));
    choice.value=old;if(choice.selectedIndex<0)choice.selectedIndex=0;
  }catch{}
}
async function preview(key){
  const cam=key==='camera';
  if(sources[key].stream)stop(key);
  const s=sources[key];s.busy=true;paint();
  try{
    const h=Number($('quality').value),fps=h===480?15:30;
    const video={height:{ideal:h,max:h},width:{ideal:Math.round(h*16/9),max:Math.round(h*16/9)},frameRate:{ideal:fps,max:fps}};
    if(cam){
      const device=$('cameras').value;
      if(device==='user' || device==='environment')video.facingMode={ideal:device};
      else if(device)video.deviceId={exact:device};
    }
    const stream=cam?await navigator.mediaDevices.getUserMedia({video,audio:false}):
      await phoneDisplay(h);
    if(sources[key]!==s){stream.getTracks().forEach(t=>t.stop());return;}
    stream.getAudioTracks().forEach(t=>t.stop());
    const track=stream.getVideoTracks()[0];
    if(!track)throw Error('Missing video');
    s.stream=new MediaStream([track]);
    track.onended=()=>{if(s===sources[key]){stop(key);note('Capture stopped.');}};
    s.tile=addTile(s.stream,'Preview');
    if(cam){s.tile.firstChild.classList.toggle('mirror',$('mirror').checked);cameras();}
    else send('apps');
    note(room?.joined?'Only you can see this preview. Choose Go live to publish.':'Preview only. Create or join a room before going live.');
  }catch(err){
    if(s!==sources[key])return;
    note(cam?'Camera unavailable. Check camera permission, close other camera apps or choose a different device.':(err.message||'Screen capture unavailable.'),true);
  }finally{s.busy=false;paint();}
}
$('mirror').onchange=()=>sources.camera.tile?.firstChild.classList.toggle('mirror',$('mirror').checked);
$('cameras').onchange=()=>{if(sources.camera.stream)preview('camera');};
function client(r){
  return new VDONinjaSDK({salt:'vdo.ninja',host:'wss://'+r.server,password:r.password,debug:false});
}
function withTimeout(promise){
  let timer;
  return Promise.race([promise,new Promise((_,reject)=>{timer=setTimeout(()=>reject(Error('Timed out')),20000);})]).finally(()=>clearTimeout(timer));
}
async function publish(key){
  const s=sources[key],r=room;
  if(!s.stream || s.client || !r?.joined || r.only)return;
  const id=(key==='camera'?'cam_':'desk_')+randomID();
  r.mine.add(id);
  const c=s.client=client(r);
  const valid=()=>r===room && s===sources[key] && s.client===c;
  c.addEventListener('disconnected',()=>{if(valid()){stop(key);note('Publishing disconnected. Start a new preview to retry.',true);}});
  paint();
  try{
    await withTimeout(c.connect());if(!valid())return;
    await withTimeout(c.joinRoom({room:r.name}));if(!valid())return;
    await withTimeout(c.publish(new MediaStream(s.stream.getVideoTracks()),{streamID:id,label:key==='camera'?'Camera':'Screen',audio:false,video:true}));
    if(!valid())return;
    s.live=true;
    if(key==='screen'){send('screen-live');shareAudio();}
    note('Live in the video room. Stop ends this source. Leave ends all video.');
    paint();
  }catch{
    if(valid()){stop(key);note('Could not publish. Check the connection and try a new preview.',true);}
  }
}
for(const key of Object.keys(sources)){
  $(key+'Pick').onclick=()=>preview(key);
  $(key+'Stop').onclick=()=>stop(key);
  $(key+'Send').onclick=()=>publish(key);
}
$('screenChoose').onclick=()=>preview('screen');
function groupName(){return ('SB_'+mixer.group).replace(/\W+/g,'_').slice(0,30);}
function groupConfig(){return mixer.group?{name:groupName(),server:defaultServer}:null;}
function mode(){
  const m=$('mode').value, g=groupConfig(), automatic=m==='group' && !!g;
  const url=$('url');
  url.hidden=m==='new';
  url.readOnly=automatic;
  url.setAttribute('aria-label',automatic?'Current SonoBus group video link':'VDO.Ninja link');
  const value=automatic?linkFor(g):m==='link'?customLink:'';
  if(url.value!==value)url.value=value;
  url.title=automatic?value:'';
  $('groupCopy').hidden=!automatic;
  $('join').disabled=m==='group'&&!g;
  $('join').textContent=m==='new'?'Create room':'Join';
  $('hint').textContent=automatic?
    'Shared room '+g.name+'. Anyone who knows the room name can join. Your SonoBus password does not apply.':'';
}
$('mode').onchange=()=>{selectedModeByUser=true;mode();};
$('url').oninput=()=>{if($('mode').value==='link')customLink=$('url').value;};
$('url').onkeydown=e=>{if(e.key==='Enter')join();};
$('groupCopy').onclick=()=>{
  const g=groupConfig();
  if($('mode').value==='group' && g){
    send('copy:'+linkFor(g));
    note('Group video link copied. Share it privately.');
  }
};
function config(){
  const m=$('mode').value;
  const r={server:defaultServer,mine:new Set(),seen:new Set(),tiles:new Map()};
  if(m==='new'){r.name='SB_'+randomID();r.password=randomID();}
  else if(m==='group'){
    const g=groupConfig();if(!g)throw Error('Join a SonoBus group first.');
    Object.assign(r,g);
  }
  else{
    const link=new URL($('url').value.trim());
    if(link.origin!=='https://vdo.ninja')throw Error();
    const q=link.searchParams;
    r.name=q.get('room')||q.get('r')||'';
    r.view=q.get('view')||q.get('v')||'';
    if(r.name && !/^[a-zA-Z0-9_]{1,30}$/.test(r.name))throw Error();
    if(r.view && !/^[a-zA-Z0-9_]{1,64}$/.test(r.view))throw Error();
    if(!r.name&&!r.view)throw Error();
    r.only=!r.name;
    const pw=q.get('password')??q.get('p');
    if(pw!==null)r.password=pw==='false'||pw==='0'?false:decodeURIComponent(pw);
    if(q.has('wss2')){
      if(!['wss.vdo.ninja','apibackup.vdo.ninja'].includes(q.get('wss2')))throw Error();
      r.server=q.get('wss2');
    }
  }
  return r;
}
function linkFor(r){
  const u=new URL('https://vdo.ninja/');
  if(r.name)u.searchParams.set('room',r.name);
  if(r.view)u.searchParams.set('view',r.view);
  if(r.password!==undefined)u.searchParams.set('password',encodeURIComponent(String(r.password)));
  u.searchParams.set('wss2',r.server);
  return u.href+'&scene&adevice=0&noaudio&deaf&nmb&nsb';
}
$('copy').onclick=()=>{if(room?.joined){send('copy:'+linkFor(room));note('Video link copied. Anyone with this link can watch. Share it privately.');}};
function leave(){
  const r=room;room=null;
  stop('camera');stop('screen');
  if(r){disconnect(r.rx);for(const tile of r.tiles.values())removeTile(tile);}
  mode();paint();note('Video disconnected. SonoBus audio stays connected.');
}
$('leave').onclick=leave;
async function join(){
  if(room)return;
  let r;
  try{r=config();r.rx=client(r);}
  catch{note('Use a VDO.Ninja room or single-view link with a supported room name and server.',true);return;}
  room=r;paint();note('Connecting to VDO.Ninja…');
  const rx=r.rx;
  async function watch(item){
    const id=typeof item==='string'?item:item?.streamID;
    if(room!==r||!id||r.mine.has(id)||r.seen.has(id)||r.view&&r.view!==id||r.seen.size>=16)return;
    r.seen.add(id);
    try{await rx.view(id,{audio:false,video:true,downloads:false});}
    catch{r.seen.delete(id);if(room===r)note('A video could not connect. Rejoin to retry.',true);}
  }
  rx.addEventListener('listing',({detail:d})=>{if(Array.isArray(d.list))d.list.forEach(watch);});
  rx.addEventListener('videoaddedtoroom',({detail:d})=>watch(d));
  rx.addEventListener('track',({detail:d})=>{
    const id=d.streamID||d.uuid;
    if(room!==r||d.track.kind!=='video'||r.mine.has(id)){d.track.stop();return;}
    removeTile(r.tiles.get(id));
    const label=id.startsWith('desk_')?'Shared screen':id.startsWith('cam_')?'Camera':'Video';
    const tile=addTile(new MediaStream([d.track]),label+' · '+id.slice(-5));
    r.tiles.set(id,tile);
    d.track.onended=()=>{if(r.tiles.get(id)===tile){removeTile(tile);r.tiles.delete(id);r.seen.delete(id);}};
  });
  rx.addEventListener('peerDisconnected',({detail:d})=>{
    removeTile(r.tiles.get(d.streamID));r.tiles.delete(d.streamID);r.seen.delete(d.streamID);
  });
  rx.addEventListener('disconnected',()=>{if(room===r){leave();note('Video connection lost. Join again to reconnect.',true);}});
  try{
    await withTimeout(rx.connect());if(room!==r)return;
    if(r.name)await withTimeout(rx.joinRoom({room:r.name}));
    if(room!==r)return;
    if(r.view)watch(r.view);
    r.joined=true;paint();
    note(r.only?'Viewing a single stream. Join a room to publish.':'Connected. Copy the video link for your friends or choose Go live to publish a preview.');
  }catch{if(room===r){leave();note('Could not connect to VDO.Ninja. Check the network and link, then try again.',true);}}
}
$('join').onclick=join;
document.addEventListener('keydown',e=>{if(e.key==='Escape'){$('tiles').querySelector('.pin')?.classList.remove('pin');grid();}});
navigator.mediaDevices?.addEventListener('devicechange',cameras);
$('licenses').onclick=async()=>{
  $('licenseDialog').showModal();
  if(!$('licenseText').textContent) $('licenseText').textContent=await (await fetch('notices.txt')).text();
};
$('dismiss').onclick=()=>$('licenseDialog').close();
$('back').onclick=()=>{leave();send('close');};
$('collapse').onclick=()=>{
  document.body.classList.toggle('monitorOnly');
  $('collapse').textContent=document.body.classList.contains('monitorOnly')?'Show inputs':'Hide inputs';
};
mode();paint();cameras();send('ready');send('apps');
