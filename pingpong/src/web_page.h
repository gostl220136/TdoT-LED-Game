// The web page both ESPs serve. It asks /api/state for the game three times a
// second and shows it from the point of view of the player at this board.
//
// Two views: the detailed page (phone) and a pure scoreboard that fills the
// screen (TV / monitor). Wide landscape screens start as scoreboard; the button
// in the top right corner switches, and ?view=board / ?view=details forces one.
#pragma once

#include <Arduino.h>

static const char kWebPage[] PROGMEM = R"html(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#000000">
<title>LED Tennis</title>
<style>
:root{--me:#2f7bff;--them:#ff4a1c;--text:#f2f3f5;--muted:#8a8f98;--line:#1e2025;color-scheme:dark}
*{box-sizing:border-box}
html,body{margin:0;background:#000}
body{color:var(--text);font:16px/1.4 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;
 -webkit-text-size-adjust:100%}
#app{max-width:560px;margin:0 auto;transition:transform 3s;
 padding:max(16px,env(safe-area-inset-top)) max(20px,env(safe-area-inset-right)) 32px max(20px,env(safe-area-inset-left))}
header{display:flex;justify-content:space-between;align-items:center;gap:12px;font-size:14px}
h1{margin:0;font-size:1.3em;line-height:1.2;color:var(--me)}
.muted,#goal{color:var(--muted)}
#goal{display:none}
.dot{display:inline-block;width:.6em;height:.6em;border-radius:50%;background:#555;margin-right:.5em}
button,.go{font:inherit;color:var(--muted);background:none;border:1px solid #2c2f36;border-radius:99px;
 padding:.5em 1.1em;cursor:pointer;white-space:nowrap;-webkit-tap-highlight-color:transparent}
button:active,.go:active{border-color:var(--muted);color:var(--text)}
.score{display:grid;grid-template-columns:1fr auto 1fr;align-items:center;text-align:center;
 margin-top:30px;transition:opacity .4s}
.off .score{opacity:.3}
.who{font-size:13px;font-weight:600;letter-spacing:.16em;text-transform:uppercase;color:var(--muted)}
.n{font-size:clamp(80px,30vw,170px);font-weight:700;line-height:1;font-variant-numeric:tabular-nums}
.me{color:var(--me)}.them{color:var(--them)}
.colon{font-size:clamp(36px,13vw,72px);font-weight:700;color:#3a3d45;padding-top:.2em}
.serve{font-size:12px;font-weight:600;letter-spacing:.12em;text-transform:uppercase;visibility:hidden}
.serve.on{visibility:visible}
.status{text-align:center;margin-top:24px}
#status{font-size:26px;font-weight:700;line-height:1.2}
#sub{font-size:15px;min-height:1.4em;margin-top:.25em}
#badge{min-height:2.2em;margin-top:.6em;font-size:13px}
#badge span{display:inline-block;padding:.3em 1em;border:1px solid;border-radius:99px;font-weight:600}
h2{margin:30px 0 4px;font-size:12px;letter-spacing:.16em;text-transform:uppercase;color:var(--muted)}
table{width:100%;border-collapse:collapse;font-size:14px}
td{padding:10px 0;border-top:1px solid var(--line);vertical-align:top}
td:last-child{padding-left:16px;text-align:right;color:var(--muted);font-variant-numeric:tabular-nums}
.go{display:flex;justify-content:space-between;margin-top:26px;padding:.85em 1.3em;color:var(--text);
 text-decoration:none}
.go span{color:var(--muted)}
[hidden]{display:none!important}

.tv body{overflow:hidden}
.tv #app{max-width:none;height:100vh;height:100dvh;padding:3vh 3.5vw;display:grid;grid-template-rows:auto 1fr auto}
.tv header{font-size:clamp(14px,2.5vh,30px)}
.tv #goal{display:block}
.tv button{opacity:.6}
.tv .score{margin:0}
.tv .n{font-size:min(33vw,58vh);line-height:.95}
.tv .colon{font-size:min(11vw,18vh)}
.tv .who{font-size:clamp(13px,2.8vh,36px)}
.tv .serve{font-size:clamp(12px,2.6vh,32px)}
.tv .status{margin:0}
.tv #status{font-size:clamp(26px,7vh,92px)}
.tv #sub{font-size:clamp(15px,3.4vh,44px)}
.tv #badge{font-size:clamp(13px,2.6vh,32px)}
.tv #more{display:none}
</style></head><body><div id="app">
<header>
 <div><h1 id="title">LED Tennis</h1><div class="muted"><span class="dot" id="dot"></span><span id="link">Connecting...</span></div></div>
 <div id="goal"></div>
 <button id="view" type="button">Scoreboard</button>
</header>
<main class="score">
 <div class="me"><div class="who">You</div><div class="n" id="my">&ndash;</div><div class="serve" id="myServe">&#9679; Serving</div></div>
 <div class="colon">:</div>
 <div class="them"><div class="who">Opponent</div><div class="n" id="their">&ndash;</div><div class="serve" id="theirServe">&#9679; Serving</div></div>
</main>
<div class="status"><div id="status">Connecting...</div><div class="muted" id="sub"></div><div id="badge"></div></div>
<section id="more" hidden>
 <h2>Game rules</h2><table id="rules"></table>
 <h2>This board</h2><table id="board"></table>
 <a class="go" id="other" hidden></a>
</section>
</div>
<script>
const COLOR=['#2f7bff','#ff4a1c'],NAME=['blue','red'];
const R=document.documentElement,$=id=>document.getElementById(id);
const DASH='–',seen={};
let fails=0;

// Only touch the page when something really changed.
function put(id,v,html){v=String(v);if(seen[id]===v)return;seen[id]=v;if(html)$(id).innerHTML=v;else $(id).textContent=v}
function esc(v){return String(v).replace(/[&<>]/g,c=>'&#'+c.charCodeAt(0)+';')}
function rows(id,list){put(id,list.map(([k,v])=>`<tr><td>${k}</td><td>${esc(v)}</td></tr>`).join(''),1)}
function secs(ms){return (ms/1000).toFixed(1)+' s'}
function uptime(s){const h=Math.floor(s/3600),m=Math.floor(s/60)%60;return (h?h+' h ':'')+(h||m?m+' min ':'')+(s%60)+' s'}

// Scoreboard or details: ?view= wins, then the last choice, then the screen.
const wide=matchMedia('(orientation:landscape) and (min-width:900px)');
let mode=new URLSearchParams(location.search).get('view');
if(mode!='board'&&mode!='details'){try{mode=localStorage.getItem('view')}catch(e){mode=null}}
function view(){
 const tv=mode=='board'||(mode!='details'&&wide.matches);
 R.classList.toggle('tv',tv);
 $('view').textContent=tv?'Details':'Scoreboard';
 if(!tv)$('app').style.transform='';
}
$('view').onclick=()=>{
 mode=R.classList.contains('tv')?'details':'board';
 try{localStorage.setItem('view',mode)}catch(e){}
 view();
};
if(wide.addEventListener)wide.addEventListener('change',view);else wide.addListener(view);
view();
// The scoreboard drifts a few pixels every minute, against OLED burn-in.
setInterval(()=>{
 if(!R.classList.contains('tv'))return;
 const d=()=>Math.round(Math.random()*12-6);
 $('app').style.transform=`translate(${d()}px,${d()}px)`;
},60000);

// [headline, line below, whose color the headline gets]
function status(s,me){
 if(!s.game)return['Looking for the master board...','Is Player 1\'s board switched on?'];
 const recent=s.eventAge<900,mine=s.eventPlayer==me;
 switch(s.phase){
  case 0:return[s.role=='master'?'Waiting for Player 2\'s board':'Waiting for the other board',
   'The game continues as soon as it is back'];
  case 1:return s.server==me?['Your serve','Press your button','me']:['Opponent serves','Get ready'];
  case 2:{
   let sub='';
   if(recent&&s.event==3)sub=mine?'Smash!':'Your opponent smashed!';
   else if(recent&&s.event==5)sub='The ball switched strips';
   else if(recent&&s.event==4&&!mine)sub='Your opponent pressed too early';
   else if(recent&&s.event==2&&!mine)sub='Your opponent returned it';
   if((s.dir>0?1:0)!=me)return['Ball on its way to your opponent',sub];
   return(s.lockedOut>>me)&1?['Too early, wait...','Your button is locked for a moment','me']
    :['Ball coming to you!',sub,'me'];
  }
  case 3:return s.lastScorer==me?['Point for you!','','me']:['Point for your opponent','','them'];
  case 4:{
   const won=s.winner==me;
   return[won?'You won!':'Your opponent won',
    s.phaseAge>=3000?'Press your button for a new game':'Game over',won?'me':'them'];
  }
 }
 return['',''];
}

function show(s){
 const me=s.me,op=1-me,r=s.rules,b=s.board;
 R.style.setProperty('--me',COLOR[me]);R.style.setProperty('--them',COLOR[op]);
 R.classList.remove('off');$('more').hidden=false;
 put('title',`Player ${me+1} · ${NAME[me]}`);
 const linked=s.game&&s.link;
 $('dot').style.background=s.solo?'#8a8f98':linked?'#3ecf6e':'#e0a020';
 put('link',s.solo?'Solo test (bot opponent)':s.role=='master'
  ?(linked?'Player 2 connected':'Player 2 not connected')
  :(linked?'Connected to master':'Master not reachable'));

 const known=s.game&&r.pointsToWin>0;
 put('goal',known?`First to ${r.pointsToWin}`:'');
 put('my',known?s.score[me]:DASH);put('their',known?s.score[op]:DASH);
 document.title=(known?`${s.score[me]} : ${s.score[op]} · `:'')+'LED Tennis';
 const serving=known&&(s.phase==1||s.phase==2);
 $('myServe').classList.toggle('on',serving&&s.server==me);
 $('theirServe').classList.toggle('on',serving&&s.server==op);

 const [text,sub,tone]=status(s,me);
 put('status',text);put('sub',sub||'');$('status').className=tone||'';

 let badge='',who='';
 if(known&&s.phase>=1&&s.phase<=3){
  const W=r.pointsToWin,a=s.score[me],o=s.score[op];
  if(a>=W-1&&o>=W-1&&a==o)badge='Deuce';
  else if(a>=W-1&&a>o){badge='Game point for you';who='me'}
  else if(o>=W-1&&o>a){badge='Game point for your opponent';who='them'}
 }
 put('badge',badge?`<span class="${who}">${badge}</span>`:'',1);

 rows('rules',r.pointsToWin?[
  ['First to',`${r.pointsToWin} points, win by 2`],
  ['Serve changes','every 2 points, every point from deuce'],
  ['Hit zone',`last ${r.hitZone} LEDs`],
  ['Smash zone',`last ${r.smashZone} LEDs, x${r.smashBoost.toFixed(2)} speed`],
  ['Serve crosses the table in',secs(r.serveMs)],
  ['Top speed: across in',secs(r.fastestMs)],
  ['Faster with every return',`+${Math.round((r.speedUp-1)*100)} %`],
  ['Chance to switch strips',`${r.switchChance} %`],
  ['Button lock after pressing too early',`${r.lockoutMs} ms`]
 ]:[['Rules','waiting for the master...']]);
 rows('board',[
  ['Board',`${s.role}, Player ${me+1} (${NAME[me]})`],
  ['LED strip',`${b.leds} LEDs on GPIO ${b.ledPin}`],
  ['Button',`GPIO ${b.buttonPin}${b.buttonPin==0?' (BOOT)':''}`],
  ['Brightness',`${Math.round(b.brightness*100/255)} %, max ${b.maxMilliamps} mA`],
  ['WiFi',`${b.ssid}, ${b.ip}`],
  b.rssi===null?['Devices on the WiFi',b.clients]:['Signal',b.rssi?b.rssi+' dBm':DASH],
  ...linkRows(s),
  ['Running for',uptime(b.uptime)],
  ['Last restart',b.restart]
 ]);
 const o=$('other');
 o.hidden=s.solo;o.href=`http://${b.otherIp}/`;
 put('other',`Player ${op+1}'s page<span>${esc(b.otherIp)} &rarr;</span>`,1);
}

// How well the two boards talk to each other (measured over the last 3 s).
function linkRows(s){
 const n=s.net;
 if(!n||s.solo||!(s.game&&s.link))return[['Link',DASH]];
 const fails=n.fails?`, ${n.fails} send errors`:'';
 return s.role=='master'
  ?[['Link round trip',`${n.rtt} ms (worst ${n.rttMax} ms)`],
    ['Messages from Player 2',`${n.rate}/s, longest gap ${n.gap} ms${fails}`]]
  :[['Updates from master',`${n.rate}/s, ${n.loss} % lost${fails}`],
    ['Longest gap / delay',`${n.gap} ms / ${n.late} ms`]];
}

function lost(){
 R.classList.add('off');
 $('dot').style.background='#555';
 put('link','No connection');
 put('status','Board not reachable');put('sub','Are you on the LED-Tennis WiFi?');
 $('status').className='';put('badge','',1);
 $('myServe').classList.remove('on');$('theirServe').classList.remove('on');
}

async function tick(){
 const ctl=window.AbortController?new AbortController():null;
 const timer=setTimeout(()=>ctl&&ctl.abort(),2500);
 try{
  const res=await fetch('/api/state',{cache:'no-store',signal:ctl?ctl.signal:undefined});
  if(!res.ok)throw 0;
  show(await res.json());fails=0;
 }catch(e){if(++fails>3)lost()}
 clearTimeout(timer);
 setTimeout(tick,500);
}
tick();
</script></body></html>
)html";
