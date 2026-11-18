import{clamp,project,projectGrouped,hit,spring}from'./honeycomb-model.mjs';import{buildIslands,headers,ScaleCache}from'./island-model.mjs';
const[catalog,profile]=await Promise.all([fetch('./widget-icons.json').then(r=>r.json()),fetch('./overview-profile.json').then(r=>r.json())]);
const scene=buildIslands(profile.cards),canvas=document.getElementById('islands'),ctx=canvas.getContext('2d'),detail=document.getElementById('details'),caption=document.getElementById('press-name'),zoomControl=document.getElementById('zoom'),cache=new ScaleCache(24);
canvas.style.cssText='position:absolute;inset:0;z-index:2;border-radius:50%';
const reduced=matchMedia('(prefers-reduced-motion: reduce)').matches;
function sprite(n){const c=document.createElement('canvas');c.width=c.height=112;const g=c.getContext('2d'),color=n.color||({light:'#D97706',media:'#2563EB',climate:'#0891B2',scenario:'#DB2777'})[n.kind]||'#7C3AED';g.beginPath();g.arc(56,56,55.3,0,Math.PI*2);const grad=g.createLinearGradient(0,0,0,112);grad.addColorStop(0,color);grad.addColorStop(1,color+"cc");g.fillStyle=grad;g.fill();const id=n.icon==='light'?'i-bulb':n.icon==='music'?'i-music':n.icon==='thermometer'?'i-thermometer':n.icon==='scene'?'i-scene':n.icon,glyph=catalog.find(i=>i.id===id)||catalog.find(i=>i.id==='i-home');const p=glyph.strokes.flat(),xs=p.map(p=>p[0]),ys=p.map(p=>p[1]),cx=(Math.min(...xs)+Math.max(...xs))/2,cy=(Math.min(...ys)+Math.max(...ys))/2;g.strokeStyle='white';g.lineWidth=4;g.lineJoin=g.lineCap='round';for(const line of glyph.strokes){g.beginPath();line.forEach(([x,y],i)=>g[i?'lineTo':'moveTo'](55.5+(x-cx)*1.58,55.5+(y-cy)*1.58));g.stroke();}return c;}
const nodes=scene.nodes.map(n=>({...n,sprite:sprite(n)}));let shown=true,panX=0,panY=0,zoom=scene.fitZoom,targetZoom=zoom,vx=0,vy=0,pressed=-1,pressedGroup=-1,focused=-1,contact,opening=-1,openingAt=0,last=performance.now(),focusTarget,pressProgress=0,currentHeaders=[],focusedDevice=-1;
const emphasis=scene.groups.map(()=>0);
let activeGroup=-1;
function items() {
  const anchors=scene.groups.map(g=>project(g,panX,panY,zoom));
  return nodes.map(n=>{
    const g=n.group;
    return {...projectGrouped(n.point,scene.groups[g],anchors[g],panX,panY,zoom,emphasis[g]),id:n.id,group:g};
  });
}
function drawFirst(){ctx.globalAlpha=1;ctx.fillStyle='black';ctx.fillRect(0,0,360,360);for(const b of items().map((b,i)=>({...b,i})).sort((a,b)=>a.size-b.size))ctx.drawImage(nodes[b.i].sprite,b.x-b.size/2,b.y-b.size/2,b.size,b.size);}
function show(){shown=true;opening=-1;vx=vy=0;contact=null;pressed=pressedGroup=-1;detail.style.display='none';canvas.style.opacity='1';drawFirst();canvas.style.display='block';caption.hidden=true;}
function fit(){show();panX=panY=0;zoom=targetZoom=scene.fitZoom;focused=-1;focusTarget=null;}
function focus(g){focused=g;targetZoom=clamp(260/Math.max(scene.groups[g].contentWidth,scene.groups[g].height),.35,1.8);focusTarget={x:-scene.groups[g].x,y:-scene.groups[g].y};vx=vy=0;}
function groupHit(x,y){if(Math.hypot(x-180,y-180)>178)return-1;return currentHeaders.findIndex(h=>h.visible&&h.opacity>=64/255&&Math.abs(x-h.x)<=h.width/2&&Math.abs(y-h.y)<=14);}
function prepare(index){const n=nodes[index];detail.replaceChildren();const img=document.createElement('img');img.src=n.sprite.toDataURL();img.width=img.height=100;const title=document.createElement('strong');title.textContent=n.name;const help=document.createElement('p');help.textContent='Предпросмотр устройства';const range=document.createElement('input');range.type='range';range.min='0';range.max='100';range.value=String(window.previewDeviceValues?.[n.id]||0);range.setAttribute('aria-label','Значение устройства');range.oninput=()=>{window.previewDeviceValues={...window.previewDeviceValues,[n.id]:+range.value};};const back=document.createElement('button');back.textContent='Вернуться к обзору';back.onclick=show;detail.append(img,title,help,range,back);detail.style.display='flex';}
function choose(index){opening=index;openingAt=performance.now();prepare(index);if(reduced)finish();}
function finish(){window.honeycombOpened=nodes[opening].id;shown=false;opening=-1;canvas.style.display='none';caption.hidden=true;if(window.honeycombState)window.honeycombState.shown=false;}
const point=e=>{const r=canvas.getBoundingClientRect();return{x:(e.clientX-r.x)*360/r.width,y:(e.clientY-r.y)*360/r.height};};
canvas.onpointerdown=e=>{if(opening>=0)return;const p=point(e);contact={...p,downX:p.x,downY:p.y,at:performance.now(),last:performance.now(),moved:Math.hypot(vx,vy)>60};vx=vy=0;focusTarget=null;pressedGroup=groupHit(p.x,p.y);pressed=pressedGroup<0?hit(items(),p.x,p.y):-1;if(pressed>=0){caption.textContent=nodes[pressed].name;caption.hidden=false;}canvas.setPointerCapture(e.pointerId);};
function move(e){if(!contact)return;const p=point(e),now=performance.now();if(Math.hypot(p.x-contact.downX,p.y-contact.downY)>=8)contact.moved=true;if(contact.moved){focused=-1;focusTarget=null;const dx=p.x-contact.x,dy=p.y-contact.y,dt=clamp((now-contact.last)/1000,.008,.1);panX+=dx/zoom;panY+=dy/zoom;vx=.6*vx+.4*dx/(zoom*dt);vy=.6*vy+.4*dy/(zoom*dt);caption.hidden=true;}contact.x=p.x;contact.y=p.y;contact.last=now;}
canvas.onpointermove=move;canvas.onpointerup=e=>{if(!contact)return;move(e);const p=point(e),duration=performance.now()-contact.at;if(!contact.moved&&duration>=30&&duration<=500){if(pressed>=0&&hit(items(),p.x,p.y)===pressed)choose(pressed);else if(pressedGroup>=0&&groupHit(p.x,p.y)===pressedGroup)focus(pressedGroup);}contact=null;pressed=pressedGroup=-1;caption.hidden=true;};canvas.onpointercancel=()=>{contact=null;pressed=pressedGroup=-1;};
function setZoom(v){targetZoom=clamp(v,.12,2);focused=-1;focusTarget=null;if(contact)contact.moved=true;}
canvas.addEventListener('wheel',e=>{e.preventDefault();setZoom(targetZoom*Math.exp((e.deltaY<0?1:-1)*.075));},{passive:false});zoomControl.oninput=e=>setZoom(+e.target.value);document.getElementById('overview-button').onclick=show;document.getElementById('fit-button').onclick=fit;
function drawText(h) {
  if (!h.visible) return;
  ctx.globalAlpha = 1;
  ctx.fillStyle = '#101014';
  ctx.beginPath();
  ctx.roundRect(h.x-h.width/2,h.y-14,h.width,28,14);
  ctx.fill();
  ctx.font = '16px Arial,sans-serif';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.fillStyle = '#ceced5';
  let text = h.name;
  while (ctx.measureText(text).width > h.width-12 && text.length > 1) text = text.slice(0,-2)+'…';
  ctx.fillText(text,h.x,h.y);
}
function tick(now){const dt=clamp((now-last)/1000,0,.1);last=now;if(shown){zoom=reduced?targetZoom:zoom+(targetZoom-zoom)*(1-Math.exp(-dt*14));if(Math.abs(zoom-targetZoom)<.001)zoom=targetZoom;pressProgress+=((contact&&pressed>=0&&!contact.moved?1:0)-pressProgress)*(1-Math.exp(-dt*24));if(focusTarget&&!contact){const k=reduced?1:1-Math.exp(-dt*12);panX+=(focusTarget.x-panX)*k;panY+=(focusTarget.y-panY)*k;if(Math.abs(panX-focusTarget.x)+Math.abs(panY-focusTarget.y)<.1)focusTarget=null;}
if(!contact&&opening<0&&!focusTarget){const bounds=[-scene.maxX,-scene.minX,-scene.maxY,-scene.minY];for(let left=dt;left>0;){const step=Math.min(.016,left);[panX,vx]=spring(panX,vx,bounds[0],bounds[1],step);[panY,vy]=spring(panY,vy,bounds[2],bounds[3],step);left-=step;}}
const blend=reduced?1:1-Math.exp(-dt*19);
if(pressedGroup<0)activeGroup=headers(scene.groups,panX,panY,zoom,activeGroup).findIndex(g=>g.visible);
emphasis.forEach((e,g)=>{
  const target=g===activeGroup?1:0;
  const next=e+(target-e)*blend;
  emphasis[g]=Math.abs(target-next)<.006?target:next;
});
const projected=items();
let nextDevice=-1;
if(zoom>=(focusedDevice>=0?1.52:1.65)&&pressedGroup<0){
  let best=128;
  projected.forEach((b,i)=>{
    if(b.group!==activeGroup)return;
    const distance=Math.hypot(b.x-180,b.y-180);
    const score=distance-(i===focusedDevice?12:0);
    if(distance<=128&&score<best){best=score;nextDevice=i;}
  });
}
focusedDevice=nextDevice;
const showDevice=focusedDevice>=0&&opening<0&&(pressed<0||contact?.moved);
const progress=opening<0?0:clamp((now-openingAt)/200,0,1);ctx.globalAlpha=1;ctx.fillStyle='black';ctx.fillRect(0,0,360,360);ctx.save();ctx.beginPath();ctx.arc(180,180,180,0,Math.PI*2);ctx.clip();if(showDevice){const b=projected[focusedDevice];ctx.beginPath();ctx.arc(b.x,b.y,b.size/2+4,0,Math.PI*2);ctx.strokeStyle="#B4B4C0";ctx.lineWidth=2;ctx.stroke();}projected.map((b,i)=>({...b,i})).sort((a,b)=>a.i===opening?1:b.i===opening?-1:a.size-b.size).forEach(b=>{let alpha=1;if(opening>=0){const ease=progress*progress*(3-2*progress);if(b.i===opening){b.x+=(180-b.x)*ease;b.y+=(180-b.y)*ease;b.size+=(220-b.size)*ease;}else alpha*=1-ease;}if(b.i===pressed&&!contact?.moved)b.size*=1-.08*pressProgress;if(Math.hypot(b.x-180,b.y-180)>180+b.size/2)return;let image=nodes[b.i].sprite;const d=Math.round(b.size);if(d>=64&&d<=112&&opening<0)image=cache.get(`${b.i}:${d}`,()=>{const c=document.createElement('canvas');c.width=c.height=d;c.getContext('2d').drawImage(nodes[b.i].sprite,0,0,d,d);return c;});ctx.globalAlpha=alpha;ctx.drawImage(image,b.x-b.size/2,b.y-b.size/2,b.size,b.size);});currentHeaders=headers(scene.groups,panX,panY,zoom,activeGroup,opening<0&&(pressed<0||contact?.moved)&&!showDevice);currentHeaders.forEach(drawText);if(showDevice)drawText({visible:true,name:nodes[focusedDevice].name,x:180,y:316,width:184});ctx.restore();ctx.globalAlpha=1;canvas.style.opacity=String(opening<0?1:1-clamp((now-openingAt-70)/130,0,1));zoomControl.value=String(targetZoom);document.getElementById('zoom-value').value=`${targetZoom.toFixed(2)}×`;
window.honeycombState={shown,panX,panY,zoom,targetZoom,fitZoom:scene.fitZoom,items:projected,groups:currentHeaders,activeGroup,focusedDevice:showDevice?nodes[focusedDevice].id:null,cacheHits:cache.hits,cacheMisses:cache.misses,cacheEntries:cache.entries.size};if(opening>=0&&progress>=1)finish();}requestAnimationFrame(tick);}show();requestAnimationFrame(tick);
