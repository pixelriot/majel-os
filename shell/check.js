const fs=require('node:fs'), assert=require('node:assert/strict');
const sim=new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync('build/shell/preview.wasm'))).exports;
sim.setup();
function frame(name){
  const pos=sim.tick(0);
  fs.writeFileSync('build/shell/'+name+'.rgba',new Uint8Array(sim.memory.buffer,pos,1440*2560*4));
}
const wait=t=>{while(t>0){sim.tick(Math.min(t,100));t-=100;}};
// Settings rows (PREF_Y 544, PREF_H 256): row centres. The second line is the page SPEECH.
const row=i=>544+256*i+128;
const ROW={INTELLIGENCE:0,INPUT:1,REPLIES:2,WIFI:3,SPEECH:4,POWER:5,
  TRANSCRIPTION:0,ENGINE:1,WAKE:2,TESTS:3};
const TAP={OTHER:1,CANCEL:6,TRANSCRIBE:5,ASK_VOICE:7,LISTEN:23,LISTEN_STOP:24,REPLIES:25,TEACH:26,MODE_LOCAL:29,MODE_OPENAI:30,HOME:31,
  INTELLIGENCE:32,SW_START:33,SW_PAUSE:34,SW_RESUME:35,SW_RESET:36,SW_OPEN:37,TEXT_ONLY:38,SPEAK:3,
  OPEN:39,CLOSE:40,TESTS:41,HARDWARE:42,BACK:43,INPUT:44,ENGINE:45,DONE:46};
const SW={EMPTY:0,RUNNING:1,PAUSED:2};
const gearIs=e=>{assert.equal(sim.tap(1260,140),e);wait(300);};
const open=()=>sim.mics()&1, opens=()=>sim.mics()>>1;
const gear=()=>{sim.tap(1260,140);wait(300);};
const speech=()=>{assert.equal(sim.tap(710,row(ROW.SPEECH)),58);wait(300);assert.equal(sim.settings()&15,8);};
const home=()=>{assert.equal(sim.tap(720,120),TAP.HOME);wait(500);};
frame('home');
// M10c: INTELLIGENCE starts OFF with a local model: the mic key records nothing
// and offers the local stopwatch, without network, microphone or key.
assert.equal(sim.tap(710,2300),TAP.ASK_VOICE);wait(500);
assert.equal(sim.stage_id(),0);assert.equal(sim.items(),0|1<<4);
frame('off-stopwatch');
assert.equal(sim.tap(720,2060),TAP.SW_START);wait(3000);
assert.equal(sim.watch_state(),SW.RUNNING);assert.ok(sim.watch_ms()>=3000);
frame('watch-running');
assert.equal(sim.tap(720,2060),TAP.SW_PAUSE);wait(1000);
const kept=sim.watch_ms();assert.equal(sim.watch_state(),SW.PAUSED);
frame('watch-paused');
assert.equal(sim.tap(1100,2060),TAP.SW_RESET);wait(300);
assert.equal(sim.watch_state(),SW.EMPTY);assert.equal(sim.watch_ms(),0);assert.ok(kept>=3000);
assert.equal(sim.tap(720,2060),TAP.SW_START);wait(1200);
assert.equal(sim.tap(720,1000),TAP.OTHER);   // the time itself is no key
home();
assert.equal(sim.items(),0);assert.equal(sim.watch_state(),SW.RUNNING);
frame('desktop-watch');
assert.equal(sim.tap(720,1980),TAP.SW_OPEN);wait(300);
assert.equal(sim.items(),0|1<<4);assert.equal(sim.watch_state(),SW.RUNNING);
console.log('OFF offers the local stopwatch: start, pause, reset, Home keeps it, desktop time opens it PASS');
home();
gear();frame('settings');
assert.equal(sim.tap(710,row(ROW.REPLIES)),TAP.OTHER);
assert.equal(sim.tap(710,row(ROW.INTELLIGENCE)),TAP.INTELLIGENCE);wait(300);
frame('settings-openai');
speech();frame('settings-speech');
assert.equal(sim.tap(710,row(ROW.TESTS)),TAP.TESTS);wait(300);frame('system-tests');
assert.equal(sim.tap(710,row(2)),TAP.HARDWARE);wait(300);frame('hardware');
assert.equal(sim.tap(710,2300),TAP.OTHER);assert.equal(opens(),0);
gearIs(TAP.BACK);                                              // back to SYSTEM TESTS
assert.equal(sim.tap(710,row(0)),TAP.TEXT_ONLY);wait(1900);
assert.equal(sim.stage_id(),5);assert.equal(open(),1);frame('text-only-record');
wait(3600);assert.equal(sim.stage_id(),10);assert.equal(open(),0);frame('text-only');
assert.equal(sim.tap(710,2300),TAP.DONE);wait(500);            // dismissed: SYSTEM TESTS, mic off
assert.equal(sim.settings()&15,2);assert.equal(open(),0);assert.equal(opens(),1);
for(const p of [8,1]){assert.equal(sim.tap(130,400),TAP.BACK);wait(300);assert.equal(sim.settings()&15,p);}
speech();assert.equal(sim.tap(710,row(ROW.TESTS)),TAP.TESTS);wait(300);
assert.equal(sim.tap(710,row(1)),TAP.SPEAK);wait(3400);frame('mic-test');
assert.equal(sim.tap(710,2300),TAP.DONE);wait(300);
gearIs(TAP.BACK);gearIs(TAP.BACK);gearIs(TAP.CLOSE);
console.log('Menu order, INTELLIGENCE, SYSTEM TESTS, HARDWARE and TEXT ONLY one-shot PASS');
// M10 demo with fixed simulated tool calls.
home();
const before=sim.watch_ms();
sim.demo(6);wait(1900);frame('record');wait(1400);frame('convert');wait(1500);frame('think');wait(1300);
assert.equal(sim.stage_id(),10);assert.equal(sim.items(),0|1<<4);assert.equal(sim.watch_state(),SW.RUNNING);
assert.ok(sim.watch_ms()>before);                              // double start never resets
frame('demo-start');
sim.demo(7);wait(6200);assert.equal(sim.items(),0|2<<4);frame('demo-battery');
sim.demo(8);wait(6200);assert.equal(sim.items(),0|1<<4|1<<8);frame('demo-large');
home();frame('demo-home');
const running=sim.watch_ms();
sim.demo(9);wait(6200);assert.equal(sim.items(),0|1<<4);assert.ok(sim.watch_ms()>=running+6000);
frame('demo-again');
console.log('M10 demo: start, battery below, larger, Home keeps it, show again PASS');
home();
sim.demo(4);wait(500);frame('wake');
wait(1400);frame('active-record');wait(1600);frame('active-convert');wait(2700);frame('ram');
assert.equal(sim.stage_id(),10);assert.equal(sim.items(),2|1<<4|5<<12);
sim.demo(5);wait(4800);frame('think');wait(2400);frame('answer');
assert.equal(sim.stage_id(),9);assert.equal(sim.tap(686,128),TAP.HOME);wait(1500);
assert.equal(sim.stage_id(),2);
console.log('Shell interaction PASS');
assert.equal(sim.tap(720,2310),TAP.LISTEN_STOP);wait(600);
assert.equal(sim.stage_id(),0);
for(const [ms,stage] of [[500,3],[1900,5],[3500,6],[4900,7],[6300,8],[7400,9]]){
  sim.demo(5);wait(ms);
  assert.equal(sim.stage_id(),stage);
  assert.equal(sim.tap(720,110),TAP.HOME);
  wait(500);assert.equal(sim.stage_id(),2);
}
sim.demo(2);wait(4800);assert.equal(sim.stage_id(),11);
console.log('Home during wake, recording, transcription, question, synthesis and playback PASS');
home();
// M11: the settings keep the microphone closed, however often INPUT changes.
assert.equal(open(),1);
gearIs(TAP.OPEN);assert.equal(open(),0);
const n=opens();
for(let i=0;i<4;i++){assert.equal(sim.tap(710,row(ROW.INPUT)),TAP.INPUT);wait(300);assert.equal(sim.settings()&15,1);}
frame('settings-auto');
assert.equal(sim.tap(710,2300),TAP.OTHER);wait(3000);
assert.equal(opens(),n);assert.equal(open(),0);
gearIs(TAP.CLOSE);assert.equal(open(),1);assert.equal(opens(),n+1);assert.equal(sim.stage_id(),2);
frame('auto');
gearIs(TAP.OPEN);assert.equal(sim.tap(710,row(ROW.INPUT)),TAP.INPUT);wait(300);
gearIs(TAP.CLOSE);wait(3000);assert.equal(open(),0);assert.equal(opens(),n+1);
console.log('Settings close the microphone, INPUT applies once after closing PASS');
gearIs(TAP.OPEN);speech();
assert.equal(sim.tap(710,row(ROW.WAKE)),TAP.TEACH);wait(1500);
assert.equal(sim.stage_id(),1);frame('teach');wait(2600);
assert.equal(sim.settings()&15,8);assert.equal(open(),0);frame('teach-settings');
// TRANSCRIPTION, ENGINE and INTELLIGENCE are independent, in both directions.
const bits=()=>[sim.settings()>>9&1,sim.settings()>>10&1,sim.settings()>>11&1];
gearIs(TAP.BACK);
for(const ai of [0,1]){
  if(bits()[0]!==ai){assert.equal(sim.tap(710,row(ROW.INTELLIGENCE)),TAP.INTELLIGENCE);wait(300);}
  speech();
  for(let i=0;i<2;i++){
    const e=bits()[1]?TAP.MODE_OPENAI:TAP.MODE_LOCAL;
    assert.equal(sim.tap(710,row(ROW.TRANSCRIPTION)),e);wait(300);assert.equal(bits()[0],ai);
    assert.equal(sim.tap(710,row(ROW.ENGINE)),TAP.ENGINE);wait(300);assert.equal(bits()[0],ai);
    if(!i&&ai)frame('settings-loading');
  }
  gearIs(TAP.BACK);
}
console.log('Teaching again returns to the settings, the three choices are independent PASS');
speech();
if(!bits()[1]){assert.equal(sim.tap(710,row(ROW.TRANSCRIPTION)),TAP.MODE_LOCAL);wait(300);}
gearIs(TAP.BACK);
for(let i=0;i<3;i++){
  assert.equal(sim.tap(710,row(ROW.POWER)),47);wait(300);
  assert.equal(sim.tap(710,row(i)),48+i);wait(200);
  sim.tap(710,1520);assert.equal(sim.settings()&15,5);
  wait(500);sim.tap(710,i===0?1860:1520);wait(300);
  assert.equal(sim.settings()&15,1);assert.equal(open(),0);
}
console.log('Power preview, confirmation guard and cancel PASS');
assert.equal(sim.tap(710,row(ROW.WIFI)),55);wait(300);
assert.equal(sim.settings()&15,6);gearIs(TAP.BACK);assert.equal(sim.settings()&15,1);
gearIs(TAP.CLOSE);sim.demo(3);wait(500);                       // Wi-Fi off
assert.equal(sim.tap(160,130),54);wait(300);assert.equal(open(),0);frame('wifi');
assert.equal(sim.tap(710,635),56);wait(500);assert.equal(sim.settings()&15,0);
assert.equal(sim.tap(160,130),54);wait(300);
gearIs(TAP.BACK);assert.equal(sim.settings()&15,0);
console.log('WI-FI page from the symbol and the row, back to where it came from PASS');
wait(3500);frame('mixed');
assert.equal(sim.tap(710,2300),TAP.ASK_VOICE);wait(4800);
assert.equal(sim.stage_id(),7);
console.log('Local speech with explicit OpenAI answers PASS');
// M12: a slow transcription shows whole elapsed seconds, never a percentage,
// and can still be cancelled.
home();
sim.demo(10);wait(3400);assert.equal(sim.stage_id(),6);frame('convert-early');
wait(3000);assert.equal(sim.stage_id(),6);frame('convert-seconds');
assert.equal(sim.tap(720,2350),TAP.CANCEL);wait(300);assert.notEqual(sim.stage_id(),6);
console.log('Slow transcription: elapsed seconds in the footer, cancel works PASS');
