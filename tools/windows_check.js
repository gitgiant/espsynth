// Tests the page's windows, Channels steps, sound browser, every Mode's settings and the phone layout. No board needed.
//   python3 tools/build.py page && node tools/windows_check.js     (needs Playwright; about 10 s)
const fs = require("fs"), path = require("path"), zlib = require("zlib");
const header = fs.readFileSync(path.join(__dirname, "..", "page_gz.h"), "utf8");
const page_html = zlib.gunzipSync(Buffer.from(header.split("PROGMEM = {")[1].match(/\d+/g).map(Number))).toString();
const {chromium}=require('playwright');
(async()=>{const b=await chromium.launch();const ctx=await b.newContext({viewport:{width:1280,height:800}});const p=await ctx.newPage();
p.on('pageerror',e=>console.log('ERR',e.message,(e.stack||'').split('\n')[1]));let fails=0;const ok=(n,v,x='')=>{if(!v)fails++;if(!v)console.log('FAIL',n,JSON.stringify(x))};
await ctx.addInitScript(()=>{window.sent=[];window.WebSocket=class{static OPEN=1;constructor(){this.readyState=1}send(d){sent.push([...new Uint8Array(d.buffer||d)])}close(){}}});
await ctx.route('http://s/',r=>r.fulfill({body:page_html,contentType:'text/html'}));await p.goto('http://s/');
const at=n=>p.evaluate(n=>{const r=wins[n].w.getBoundingClientRect();return [r.x,r.y,r.width,r.height].map(Math.round)},n);
const drag=async(x,y,dx,dy)=>{await p.mouse.move(x,y);await p.mouse.down();await p.mouse.move(x+dx/2,y+dy/2);await p.mouse.move(x+dx,y+dy);await p.mouse.up()};
const open=()=>p.evaluate(()=>Object.values(wins).filter(o=>o.open).map(o=>o.name).join());
ok('default',await open()==='Rack,Roll,Playlist,Mixer',await open());
let a=await at('Mixer');await drag(a[0]+150,a[1]+12,-100,-60);let c=await at('Mixer');ok('move',Math.abs(c[0]-a[0]+100)<10&&Math.abs(c[1]-a[1]+60)<10,[a,c]);
a=c;await drag(a[0]+a[2]-4,a[1]+a[3]-4,-120,-80);c=await at('Mixer');ok('size',Math.abs(c[2]-a[2]+120)<10&&Math.abs(c[3]-a[3]+80)<10,[a,c]);
await drag(c[0]+150,c[1]+12,-3000,-3000);c=await at('Mixer');ok('stays in',c[0]>=172&&c[1]>=40,c);
await p.mouse.dblclick(c[0]+150,c[1]+12);let f=await at('Mixer');ok('fill',f[2]>1090&&f[3]>740,f);await p.mouse.dblclick(f[0]+150,f[1]+12);ok('unfill',(await at('Mixer'))[2]===c[2]);
await p.click('#tabSynth');await p.click('#tabRack');await p.click('#tabRack');ok('close on 2nd click',!(await open()).includes('Rack'));
await p.reload();ok('kept',(await open())==='Synth,Roll,Playlist,Mixer',await open());ok('kept place',''+await at('Mixer')===''+c,await at('Mixer'));
await p.selectOption('#arrange','tile');for(const n of ['Synth','Roll','Playlist','Mixer'])ok('tile '+n,(await at(n))[2]>530,await at(n));
await p.selectOption('#arrange','write');
// Record: down and up are told apart by the board
{const r=await p.evaluate(()=>{sent.length=0;const r=document.getElementById('rec').getBoundingClientRect();return [r.x+r.width/2,r.y+r.height/2]});const recs=()=>p.evaluate(()=>sent.filter(m=>m[0]===MSG.RECORD).map(m=>m[2]).join());
await p.mouse.move(...r);await p.mouse.down();ok('Rec down',await recs()==='2',await recs());await p.mouse.up();ok('Rec up',await recs()==='2,3',await recs());
await p.evaluate(()=>document.activeElement?.blur());await p.keyboard.down('r');await p.keyboard.up('r');ok('R',await recs()==='2,3,2,3',await recs())}
// steps
const lane=await p.evaluate(()=>{const r=rackRows[2].lane.getBoundingClientRect();return [r.x,r.y+10,r.width/16]});
const notes=()=>p.evaluate(()=>[...patterns[PAT].notes.values()].map(n=>[n.ch,n.key,n.start,n.len].join()).sort().join(' '));
await p.mouse.click(lane[0]+lane[2]*4.5,lane[1]);ok('step',await notes()==='2,60,96,24',await notes());ok('sent',await p.evaluate(()=>sent.some(m=>m[0]===MSG.SEQ_EDIT||m.length===2+13||m.length>=12)));
ok('chan',await p.evaluate(()=>CH)===2);
await drag(lane[0]+lane[2]*8.5,lane[1],lane[2]*3,0);let nn=(await notes()).split(' ').length;ok('paint',nn>=3,nn);
await p.waitForTimeout(100);await p.mouse.click(lane[0]+lane[2]*4.5,lane[1]);ok('step off',!(await notes()).includes('2,60,96,'),await notes());
await p.waitForTimeout(100);ok('lit',await p.evaluate(()=>rackRows[2].lane.querySelectorAll('.on').length)===nn-1);
await p.evaluate(()=>$('undo').click());ok('undo',(await notes()).split(' ').length===nn);
// browser
await p.click('#browser summary');await p.click('#browser details button');ok('pick',await p.evaluate(()=>source[CH]&&soundName(CH)===document.querySelector('#browser button.sel').textContent));
// modes: every setting in use shows, nothing overflows
await p.evaluate(()=>{arrange('sound');document.body.offsetWidth});
for(let m=0;m<9;m++){const o=await p.evaluate(m=>{setParam(CH,ID.mode,m);const v=$('viewSynth');return {m,name:PARAMS[ID.mode].choices[m],sw:v.scrollWidth-v.clientWidth,over:[...v.querySelectorAll('.card *')].filter(e=>e.offsetParent&&e.scrollWidth>e.clientWidth+1&&!['SELECT','OPTION','SPAN','INPUT'].includes(e.tagName)).map(e=>e.className+'|'+e.textContent.slice(0,20)).slice(0,3),h:v.scrollHeight}},m);ok('mode '+m,o.sw<=0&&!o.over.length,o)}
// slices: the cuts come from the board, a click plays one, the button writes them as notes
{await ctx.route('**/slices?*',r=>r.fulfill({body:'0 1000 2000 3000 4000'}));let asked='';await ctx.route('**/slices.notes*',r=>{asked=r.request().url();r.fulfill({body:'3 4 slices, now pattern 3'})});await ctx.route('**/sample.peaks*',r=>r.fulfill({body:Buffer.alloc(1024,40)}));
await p.evaluate(()=>{setParam(CH,ID.mode,4);samples[0]={len:4000,rate:44100,bpm:0,beats:0,name:'x'};setParam(CH,ID.smpSlice,1)});await p.waitForTimeout(400);ok('4 slices',await p.evaluate(()=>cuts.length===5&&smpInfo.textContent.startsWith('4 slices')&&!smpNotes.hidden));
const r=await p.evaluate(()=>{smpView.scrollIntoView();const r=smpView.getBoundingClientRect();return [r.x,r.y+r.height/2,r.width]});await p.evaluate(()=>{sent.length=0});await p.mouse.click(r[0]+r[2]*.6,r[1]);ok('a click plays slice 3',await p.evaluate(()=>sent.some(m=>m[0]===MSG.NOTE_ON&&m[2]===62)&&sent.some(m=>m[0]===MSG.NOTE_OFF&&m[2]===62)),await p.evaluate(()=>sent));
await p.evaluate(()=>smpNotes.click());await p.waitForTimeout(200);ok('to notes',/ch=\d&pattern=1$/.test(asked)&&await p.evaluate(()=>PAT)===2,asked);await p.evaluate(()=>{showPattern(0);setParam(CH,ID.smpSlice,0)});await p.waitForTimeout(300);ok('off again',await p.evaluate(()=>!cuts.length&&smpNotes.hidden))}
await p.evaluate(()=>setParam(CH,ID.mode,0));
for(const [w,h] of [[1024,700],[1920,1080],[800,600]]){await p.setViewportSize({width:w,height:h});await p.evaluate(()=>{for(const n in wins)openWin(n)});await p.waitForTimeout(100);
 const o=await p.evaluate(()=>[document.documentElement.scrollWidth-innerWidth,...Object.values(wins).filter(o=>{const r=o.w.getBoundingClientRect();return r.right>innerWidth+1||r.bottom>innerHeight+1}).map(o=>o.name)]);ok('fits '+w,o.length===1&&o[0]<=0,o)}
// automation curves
await p.setViewportSize({width:1280,height:800});
await p.evaluate(()=>{arrange('mix');autoNew();const a=autos[autoSel];a.pts[0].value=.1;a.pts[1].value=.9;autoPaint()});await p.waitForTimeout(100);
const hd=()=>p.evaluate(()=>{const h=bendAt(0),r=aCanvas.getBoundingClientRect();return [r.x+h.x,r.y+h.y,autos[autoSel].pts[0].tension,autos[autoSel].pts.length,autos[autoSel].pts[0].shape]});
let v=await hd();await drag(v[0],v[1],0,-20);let v2=await hd();ok('bend up',v2[2]<0&&v2[3]===2&&v2[1]<v[1]-5,[v,v2]);
await p.waitForTimeout(80);ok('bend sent',await p.evaluate(()=>{const m=sent.filter(m=>m[0]===MSG.AUTO).at(-1);return m.length===18&&m[10]>128}));
await p.mouse.click(v2[0],v2[1],{button:'right'});await p.click('.menu button:nth-child(4)');v=await hd();ok('shape',v[4]===3&&v[3]===2&&await p.evaluate(()=>shapeMenu.hidden),v);
// Live FX: the board says the names, a held pad sends down and up, this computer's numpad too, the state lights the pads
await p.evaluate(()=>{openWin('Live');sent.length=0;liveOnNames([...Array(16)].map((_,i)=>'Fx '+i+'\ta|b|c').concat([...Array(5)].map((_,i)=>'Set '+i+'\tx|y')).join('\n'))});
ok('live: open said',await p.evaluate(()=>sent.some(m=>m.join()==='48,0,5,1')),await p.evaluate(()=>sent));
{const r=await p.evaluate(()=>{const r=liveButtons[11].getBoundingClientRect();return [r.x+20,r.y+20]});await p.evaluate(()=>{sent.length=0});await p.mouse.move(...r);await p.mouse.down();ok('live: down',await p.evaluate(()=>sent.map(String).join(' '))==='48,0,0,0,1');await p.mouse.move(5,5);await p.mouse.up();ok('live: up',await p.evaluate(()=>sent.map(String).join(' '))==='48,0,0,0,1 48,0,0,0,0',await p.evaluate(()=>sent));
await p.evaluate(()=>{sent.length=0});const ch=await p.evaluate(()=>CH);await p.keyboard.down('Numpad7');await p.keyboard.up('Numpad7');ok('live: numpad',await p.evaluate(()=>sent.map(String).join(' '))==='48,0,0,6,1 48,0,0,6,0'&&await p.evaluate(()=>CH)===ch);
await p.evaluate(()=>{const b=new Uint8Array(12+5+32);b[0]=48;b[2]=0x81;b[4]=0x80;b[6]=1;b[8]=255;b[9]=7;b[10]=216;b[17+7]=2;b[33+7]=60;liveOnMsg(new DataView(b.buffer))});
ok('live: state',await p.evaluate(()=>liveButtons.filter(b=>b.classList.contains('sel')).length===3&&liveName.textContent==='Fx 7'&&liveCharacter.value==='2'&&liveAmount.value==='60'&&liveDj.value==='-40'&&liveTarget.value==='0'));
if(process.argv[2])await p.screenshot({path:process.argv[2]});
await p.evaluate(()=>{sent.length=0;closeWin('Live')});ok('live: closed said',await p.evaluate(()=>sent.some(m=>m.join()==='48,0,5,0')))}
// playlists: the board says them, a button sends the new order
await p.evaluate(()=>{openWin('Song');const b=new TextEncoder().encode('.Two\nOne\nTwo\tNeon Rain\tMorning Mist');listsOnMessage(new DataView(b.buffer));sent.length=0});
ok('playlist shown',await p.evaluate(()=>$('plsPick').value==='Two'&&$('plsSongs').children.length===2&&$('plsCard').querySelectorAll('.field').length===1));
if(process.argv[3])await (await p.$('#plsCard')).screenshot({path:process.argv[3]});
await p.evaluate(()=>$('plsSongs').children[1].querySelector('button').click());ok('playlist order',await p.evaluate(()=>String.fromCharCode(...sent.at(-1).slice(2))==='STwo\nMorning Mist\nNeon Rain'),await p.evaluate(()=>sent));
// phone
await p.setViewportSize({width:390,height:844});await p.waitForTimeout(100);
for(const n of ['Rack','Synth','Roll','Playlist','Mixer','Live','Scale','Song','Setup','Claude','Pins','Keys']){await p.evaluate(n=>openWin(n),n);await p.waitForTimeout(40);const o=await p.evaluate(n=>{const v=$('view'+n);const out=[...v.querySelectorAll('*'),v].filter(e=>e.offsetParent&&!e.closest('#strips,#rollBar,#plBar,#keys')&&e.getBoundingClientRect().right>innerWidth+1).map(e=>e.tagName+'#'+e.id+'.'+e.className).slice(0,5);return [Object.values(wins).filter(o=>!o.w.hidden).map(o=>o.name).join(),v.scrollWidth-v.clientWidth,document.documentElement.scrollWidth,out]},n);ok('phone '+n,o[1]<=0&&o[2]<=390&&!o[3].length&&o[0].startsWith(n),o)}
await p.setViewportSize({width:1280,height:800});await p.waitForTimeout(100);ok('back',(await open()).split(',').length>5);
console.log(fails?fails+' failed':'all passed');await b.close();process.exit(fails?1:0)})()
