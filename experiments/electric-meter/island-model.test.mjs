import assert from'node:assert/strict';import fs from'node:fs';import{buildIslands,headers,ScaleCache}from'./island-model.mjs';import{project}from'./honeycomb-model.mjs';
const fixture=JSON.parse(fs.readFileSync(new URL('./overview-profile.json',import.meta.url))).cards,scene=buildIslands(fixture);
assert.equal(scene.nodes.length,fixture.filter(c=>c.kind!=='group').length);assert(scene.nodes.every(c=>c.kind!=='group'&&!c.id.startsWith('meter-')));
for(const g of scene.groups){assert(g.members.length);for(const n of g.members)assert.equal(n.parent||'',fixture.find(c=>c.id===n.id).parent||'');}
function separated(s){
  for(let i=0;i<s.nodes.length;i++)for(let j=i+1;j<s.nodes.length;j++){
    const a=s.nodes[i].point,b=s.nodes[j].point;
    assert(Math.hypot(a.x-b.x,a.y-b.y)>67.9);
  }
  for(const g of s.groups){
    const found=new Set([g.members[0]]);
    for(const _ of g.members)for(const a of found)for(const b of g.members)
      if(Math.hypot(a.point.x-b.point.x,a.point.y-b.point.y)<77)found.add(b);
    assert.equal(found.size,g.members.length);
  }
}
separated(scene);const b=scene.nodes.map(n=>({...project(n.point,0,0,scene.fitZoom),group:n.group}));assert(b.every(n=>Math.hypot(n.x-180,n.y-180)+n.size/2<178));assert.equal(headers(scene.groups,0,0,scene.fitZoom).filter(g=>g.visible).length,1);
let between=Infinity,within=Infinity;
for(let i=0;i<scene.nodes.length;i++)for(let j=i+1;j<scene.nodes.length;j++){
  const a=scene.nodes[i],b=scene.nodes[j];
  const gap=Math.hypot(a.point.x-b.point.x,a.point.y-b.point.y)-66;
  if(a.group===b.group)within=Math.min(within,gap);else between=Math.min(between,gap);
}
assert(Math.abs(between-2*within)<.3,`minimum gaps ${between} and ${within}`);
const worst=[];for(let i=0;i<22;i++){worst.push({id:'g'+i,kind:'group',name:'Группа '+i},{id:'n'+i,parent:'g'+i,kind:'light',name:'Устройство '+i});}for(const kind of['media','light','climate','scenario'])worst.push({id:'root-'+kind,kind,name:kind});const many=buildIslands(worst);assert.equal(worst.length,48);assert.equal(many.groups.length,26);assert.equal(many.nodes.length,26);separated(many);assert(many.nodes.every(n=>{const b=project(n.point,0,0,many.fitZoom);return Math.hypot(b.x-180,b.y-180)+b.size/2<178;}));
const nested=buildIslands([{id:'outer',kind:'group',name:'Кабинет'},{id:'inner',parent:'outer',kind:'group',name:'Свет'},{id:'leaf',parent:'inner',kind:'light',name:'Лампа'}]);assert.equal(nested.groups[0].name,'Кабинет / Свет');assert.equal(nested.nodes[0].id,'leaf');
assert.equal(buildIslands([{id:'empty',kind:'group',name:'Пустая'}]).nodes.length,0);
const cache=new ScaleCache(2);let builds=0;const build=()=>++builds;cache.get('a:112',build);cache.get('a:112',build);assert.equal(builds,1);cache.get('b:96',build);cache.get('c:80',build);assert(!cache.entries.has('a:112'));assert.equal(cache.entries.size,2);cache.clear();assert.equal(cache.entries.size,0);
console.log('PASS: leaf-only islands, hierarchy labels, connected groups on the shared honeycomb, readable live-profile headers,26-group boundary, fit-all, empty groups and bounded scale-cache reuse');
