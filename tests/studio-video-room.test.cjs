const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const { webcrypto } = require('node:crypto');

// Exercise the real video script with a minimal DOM, host bridge and mock SDK;
// no VDO.Ninja connection, audio or camera is needed.
const video = process.env.STUDIO_VIDEO_DIR || path.resolve(__dirname, '../Source/video');
const script = fs.readFileSync(path.join(video, 'video.js'), 'utf8');
const html = fs.readFileSync(path.join(video, 'index.html'), 'utf8');
function fixture() {
  const elements = new Map();
  const classes = () => ({toggle() {}, remove() {}, contains() {return false;}});
  const element = () => ({
    value:'', hidden:false, disabled:false, readOnly:false, checked:false,
    classList:classes(), children:[], options:[], add(){}, setAttribute(){},
    querySelector(){return element();}, addEventListener(){},
  });
  for (const [,id] of html.matchAll(/\bid="([^"]+)"/g)) elements.set(id, element());
  const $ = id => {assert.ok(elements.has(id), id);return elements.get(id);};
  $('mode').value='new';$('mode').options=[{}, {disabled:true}, {}];
  $('apps').options=[{}, {}];$('apps').selectedIndex=0;
  $('cameras').options=[{}, {}, {}];$('quality').value='720';
  $('tiles').querySelector=()=>null;
  const sent=[], joined=[], instances=[];
  class SDK extends EventTarget {
    constructor(config){super();this.config=config;instances.push(this);}
    async connect(){}
    async joinRoom({room}){joined.push(room);}
    async disconnect(){}
  }
  const context=vm.createContext({
    document:{getElementById:$,addEventListener(){},body:{classList:classes()}},
    navigator:{mediaDevices:{enumerateDevices:async()=>[],addEventListener(){}}},
    SonoHost:{postMessage:m=>sent.push(m)}, VDONinjaSDK:SDK, EventTarget, MessageEvent,
    URL, crypto:webcrypto, setTimeout, clearTimeout, console, Option: class {},
  });
  context.window=context;
  vm.runInContext(script,context);
  const state=group=>context.sonoMessage({kind:'state',group,active:false,busy:false,owned:false,send:true,muted:false});
  const choose=value=>{$('mode').value=value;$('mode').onchange();};
  const join=async()=>{$('join').onclick();await new Promise(r=>setImmediate(r));};
  const check= (group,expected) =>{
    state(group);
    assert.equal($('mode').value,'group');
    assert.equal($('url').hidden,false);
    assert.equal($('url').readOnly,true);
    assert.equal($('groupCopy').hidden,false);
    const link=new URL($('url').value);
    assert.equal(link.searchParams.get('room'),expected);
    assert.equal(link.searchParams.get('wss2'),'wss.vdo.ninja');
    return link.href;
  };
  return {$,state,choose,join,check,sent,joined,instances};
}
test('Auto-fill group, copy before and after join, preserve manual modes and never auto-publish',async()=>{
  const {$,state,choose,join,check,sent,joined,instances}=fixture();
  state('');
  assert.equal($('mode').value,'new');
  assert.equal($('url').hidden,true);
  assert.equal($('mode').options[1].disabled,true);
  const link=check('My group 123','SB_My_group_123');
  assert.equal(instances.length,0);
  $('groupCopy').onclick();
  assert.equal(sent.at(-1),'copy:'+link);
  await join();
  assert.deepEqual(joined,['SB_My_group_123']);
  assert.equal($('copy').hidden,false);
  $('copy').onclick();
  assert.equal(sent.at(-1),'copy:'+link);
  $('leave').onclick();
  assert.equal($('url').value,link);
  check('Changed/group!','SB_Changed_group_');
  check('long'+'a'.repeat(50),('SB_long'+'a'.repeat(50)).slice(0,30));
  choose('link');
  const custom='https://vdo.ninja/?room=ManualRoom&password=secret';
  $('url').value=custom;$('url').oninput();
  state('Another group');
  assert.equal($('mode').value,'link');
  assert.equal($('url').value,custom);
  assert.equal($('url').readOnly,false);
  assert.equal($('groupCopy').hidden,true);
  await join();
  assert.equal(joined.at(-1),'ManualRoom');
  $('leave').onclick();
  assert.equal($('url').value,custom);
  choose('group');check('Another group','SB_Another_group');
  choose('link');assert.equal($('url').value,custom);
  choose('new');state('Yet another group');
  assert.equal($('mode').value,'new');
  assert.equal($('url').hidden,true);
  await join();
  assert.match(joined.at(-1),/^SB_[0-9a-f]{24}$/);
  assert.equal(instances.length,3);
  $('leave').onclick();choose('group');state('');
  assert.equal($('mode').value,'new');
  assert.equal($('mode').options[1].disabled,true);
});
test('Manual link choice before the first Android state message is honored',()=>{
  const {$,choose,state}=fixture();
  choose('link');
  $('url').value='https://vdo.ninja/?room=Manual';$('url').oninput();
  state('A group');
  assert.equal($('mode').value,'link');
  assert.equal($('url').value,'https://vdo.ninja/?room=Manual');
});
