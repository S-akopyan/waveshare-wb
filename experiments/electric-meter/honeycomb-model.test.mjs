import assert from 'node:assert/strict';
import{position,project,hit,spring}from'./honeycomb-model.mjs';
const nodes=Array.from({length:51},(_,i)=>position(i));
assert.equal(new Set(nodes.map(p=>`${p.x},${p.y}`)).size,51);
for(let i=0;i<51;i++)for(let j=i+1;j<51;j++)assert(Math.hypot(nodes[i].x-nodes[j].x,nodes[i].y-nodes[j].y)>75.9);
for(const zoom of[.35,.5,1,2])for(const p of nodes){const b=project(p,0,0,zoom);assert(Number.isFinite(b.x+b.y+b.size));assert(b.size>=7&&b.size<=112);}
assert(project({x:0,y:0},0,0,1).size>project({x:180,y:0},0,0,1).size);
assert.equal(hit([{x:180,y:180,size:20},{x:180,y:180,size:50}],180,180),1);
assert.equal(hit([{x:360,y:180,size:100}],360,180),-1);
for(const start of[-1000,1000]){let x=start,v=700;for(let i=0;i<3000;i++)[x,v]=spring(x,v,-100,100,.016);assert(x>=-100&&x<=100);assert.equal(v,0);}
assert(nodes.every(p=>{const b=project(p,0,0,.35);return Math.hypot(b.x-180,b.y-180)+b.size/2<178;}));
console.log('PASS:51 unique hex positions, spacing, fit-all zoom, radial scaling, hit priority and spring convergence');
const expand=v=>(v|(v<<16))&0x07e0f81f,mix=(a,b,w)=>(((a*(32-w)+b*w)>>>0)>>>5)&0x07e0f81f,compact=v=>(v|(v>>>16))&65535;
let seed=12345;const random=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed;};
for(let i=0;i<20000;i++){const a=random()&65535,b=random()&65535,w=random()%33,v=compact(mix(expand(a),expand(b),w));for(const [shift,mask]of[[0,31],[5,63],[11,31]])assert.equal((v>>>shift)&mask,Math.floor((((a>>>shift)&mask)*(32-w)+((b>>>shift)&mask)*w)/32));}
assert.equal(compact(expand(0xf800)),0xf800);assert.equal(compact(expand(0x07e0)),0x07e0);assert.equal(compact(expand(0x001f)),0x001f);
console.log('PASS: packed RGB565 interpolation matches channel-wise reference on20000 cases and preserves primary colors');
