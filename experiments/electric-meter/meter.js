const ns='http://www.w3.org/2000/svg', $=id=>document.getElementById(id);
function el(tag, attrs, parent){const node=document.createElementNS(ns,tag);for(const [k,v] of Object.entries(attrs))node.setAttribute(k,v);parent.appendChild(node);return node;}
for(const [cx,max,unit] of [[112,300,'V'],[248,40,'A']]){
 el('circle',{cx,cy:96,r:34,fill:'none',stroke:'#a0aa98','stroke-width':'.5'},$('scales'));
 for(let i=0;i<=20;i++){const a=(-135+i*13.5)*Math.PI/180,r=i%5===0?26:29;el('line',{x1:cx+Math.sin(a)*r,y1:96-Math.cos(a)*r,x2:cx+Math.sin(a)*32,y2:96-Math.cos(a)*32,stroke:'#485744','stroke-width':i%5===0?1:.5},$('scales'));if(i%5===0){el('text',{x:cx+Math.sin(a)*21,y:99-Math.cos(a)*21,'text-anchor':'middle','font-size':5,fill:'#4a5846'},$('scales')).textContent=String(max*i/20);}}
 el('text',{x:cx,y:113,'text-anchor':'middle','font-size':6,fill:'#4a5846'},$('scales')).textContent=unit;
}
const centers=[72,101,129,158,187,220,249,278];
const digits=Array.from({length:8},(_,i)=>[el('text',{x:centers[i],y:149,'text-anchor':'middle',class:'register',style:'font-family:Arial,sans-serif;font-weight:600;filter:drop-shadow(0 1px 1px #000)'},$('digits')),el('text',{x:centers[i],y:188,'text-anchor':'middle',class:'register',style:'font-family:Arial,sans-serif;font-weight:600;filter:drop-shadow(0 1px 1px #000)'},$('digits'))]);
for(const [id,cx] of [['voltHand',134],['ampHand',225]]){const hand=$(id);hand.innerHTML='';hand.style.fill='#ece8e0';hand.style.stroke='#ece8e0';el('path',{d:`M${cx-1} 77 ${cx} 52 ${cx+1} 77 ${cx} 82Z`},hand);el('circle',{cx,cy:77,r:3,fill:'#ece8e0'},hand);}
$('power').setAttribute('y',195);$('power').style.fill='#ece8e0';$('power').style.fontSize='14px';
const detail=[127,252].map(x=>el('text',{x,y:223,'text-anchor':'middle','font-family':'Arial,sans-serif','font-size':14,fill:'#ece8e0'},$('dynamic')));
const disk=[el('line',{y1:264,y2:280,stroke:'#242925','stroke-width':5},$('disk'))];
let target=1.84,power=1.84,kwh=1284.762,previous=performance.now(),phase=0,lastLoad=1.84;
const meters=[{id:'electricity',target:1.84,power:1.84,total:1284.762,phase:0,last:1.84},{id:'cold',target:6.2,power:6.2,total:128.347,phase:0,last:6.2},{id:'hot',target:3.5,power:3.5,total:86.912,phase:0,last:3.5}];
let selected=0;
const nav=document.createElement('nav');nav.setAttribute('aria-label','Счётчики');document.querySelector('.controls').before(nav);
for(const [i,name] of ['Электричество','Холодная вода','Горячая вода'].entries()){const button=document.createElement('button');button.textContent=name;button.onclick=()=>select(i);nav.append(button);}
function select(i){selected=(i+3)%3;const m=meters[selected];target=m.target;power=m.power;kwh=m.total;phase=m.phase;
 document.querySelector('#meter > image').setAttribute('href',['./dark-electric-face.png','./dark-cold-face.png','./dark-hot-face.png'][selected]);$('meter').dataset.card=m.id;
 $('load').max=selected?'20':'8';$('kettle').textContent=selected?'Душ · 6 л/мин':'Чайник · 2.2 кВт';$('idle').textContent=selected?'Тонкая струя · 0.5 л/мин':'Ожидание · 0.12 кВт';
 document.querySelector('label[for="load"]').firstChild.textContent=selected?'Демонстрационный расход ':'Демонстрационная нагрузка ';
 document.querySelector('.copy > p').textContent=selected?'Механический водосчётчик: барабаны считают объём в м³, стрелки показывают расход и температуру, а метка вращается пропорционально потоку.':'Механический электросчётчик: барабаны считают энергию, стрелки показывают напряжение и ток, а диск вращается пропорционально нагрузке.';
 document.querySelector('.foot').textContent='Свайп влево / вправо — счётчик. Кольцо — нагрузка или расход. Касание — включить / выключить. Данные демонстрационные.';
 [...nav.children].forEach((b,j)=>b.setAttribute('aria-pressed',String(i===j)));setLoad(target);
}
window.selectDemoMeter=select;
const reduced=matchMedia('(prefers-reduced-motion: reduce)').matches;
function setLoad(v){target=Math.max(0,Math.min(selected?20:8,v));meters[selected].target=target;$('load').value=String(target);$('loadValue').value=`${target.toFixed(2)} ${selected?'л/мин':'кВт'}`;$('toggle').setAttribute('aria-pressed',String(!target));$('toggle').textContent=selected?(target?'Перекрыть воду':'Открыть воду'):(target?'Отключить нагрузку':'Включить нагрузку');}
$('load').oninput=e=>setLoad(+e.target.value);$('toggle').onclick=()=>{if(target){meters[selected].last=target;setLoad(0);}else setLoad(meters[selected].last);};$('kettle').onclick=()=>setLoad(selected?6:2.2);$('idle').onclick=()=>setLoad(selected?.5:.12);
let contact;
$('meter').style.userSelect='none';
$('meter').style.touchAction='none';$('meter').onpointerdown=e=>{contact={x:e.clientX,y:e.clientY,at:performance.now(),moved:false,handled:false};$('meter').setPointerCapture(e.pointerId);};
function track(e){if(!contact)return;const dx=e.clientX-contact.x,dy=e.clientY-contact.y;if(dx*dx+dy*dy>=64)contact.moved=true;if(!contact.handled&&dy>=32&&dy*2>Math.abs(dx)*3){contact.handled=true;window.openOverview?.();}else if(!contact.handled&&Math.abs(dx)>=32&&Math.abs(dx)*2>Math.abs(dy)*3){contact.handled=true;select(selected+(dx<0?1:-1));}}
$('meter').onpointermove=track;$('meter').onpointerup=e=>{if(!contact)return;track(e);const duration=performance.now()-contact.at;if(!contact.moved&&!contact.handled&&duration>=30&&duration<=280)$('toggle').click();contact=null;};$('meter').onpointercancel=()=>contact=null;
$('meter').addEventListener('wheel',e=>{e.preventDefault();setLoad(target+(e.deltaY<0?1:-1)*(selected?.2:.1));},{passive:false});select(0);
function frame(now){const dt=Math.min((now-previous)/1000,.1);previous=now;meters.forEach((m,i)=>{const old=m.power;m.power+=(m.target-m.power)*(1-Math.exp(-dt/.45));if(Math.abs(m.power-m.target)<.0001)m.power=m.target;m.total+=(old+m.power)*.5*dt/(i?60000:3600);m.phase=(m.phase+(old+m.power)*.5*dt/(i?60:6))%1;});const m=meters[selected];target=m.target;power=m.power;kwh=m.total;phase=m.phase;
 $('power').textContent=power.toFixed(2);const volts=230+Math.sin(now/8000)*1.4;
 $('voltHand').setAttribute('transform',`rotate(${-135+270*(selected?power/30:volts/400)} 134 77)`);$('ampHand').setAttribute('transform',`rotate(${-135+270*(selected?(selected===1?12:58)/100:(power*1000/volts)/40)} 225 77)`);
 detail[0].textContent=(selected?(selected===1?12:58):volts).toFixed(0);detail[1].textContent=(selected?3.2:power*1000/volts).toFixed(2);
 for(let i=0;i<8;i++){const n=kwh*1000/10**(7-i),integer=Math.floor(n),fraction=n-integer,carry=i===7?fraction:Math.max(0,(fraction-.9)*10),offset=reduced?0:carry*39;digits[i][0].textContent=String(integer%10);digits[i][1].textContent=String((integer+1)%10);digits[i][0].setAttribute('y',149-offset);digits[i][1].setAttribute('y',188-offset);}
 disk.forEach(line=>{const angle=(reduced?0:phase)*Math.PI*2,x=179+Math.sin(angle)*84;line.setAttribute('x1',x);line.setAttribute('x2',x);line.setAttribute('opacity',Math.cos(angle)>0?Math.sqrt(Math.cos(angle)):0);});
 window.meterState={card:m.id,target,power,kwh,phase,volts,amps:power*1000/volts,meters};requestAnimationFrame(frame);
}requestAnimationFrame(frame);
