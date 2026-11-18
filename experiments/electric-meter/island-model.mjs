import { clamp, position, project } from './honeycomb-model.mjs';

function layout(sizes) {
  const points = [], centers = [], radii = [];
  for (const size of sizes) {
    const local = Array.from({length: size}, (_, i) => position(i));
    const x = local.reduce((sum, p) => sum + p.x, 0) / size;
    const y = local.reduce((sum, p) => sum + p.y, 0) / size;
    const radius = Math.max(...local.map(p => Math.hypot(p.x - x, p.y - y)));
    let anchor;
    for (let i = 0; ; i++) {
      const p = position(i);
      anchor = {x: p.x * .64, y: p.y * .64};
      if (centers.every((c, g) => Math.hypot(c.x - anchor.x, c.y - anchor.y) >= radius + radii[g] + 93)) break;
    }
    centers.push(anchor);
    radii.push(radius);
    points.push(...local.map(p => ({x: p.x - x + anchor.x, y: p.y - y + anchor.y})));
  }
  return {points, centers};
}
export function buildIslands(cards){const groups=[],nodes=[],byId=new Map(cards.map(c=>[c.id,c]));const defaults={media:['@media','Мультимедиа'],light:['@light','Освещение'],climate:['@climate','Климат'],scenario:['@scenes','Сценарии']};
 for(const card of cards){if(card.kind==='group')continue;let[id,name]=defaults[card.kind]||defaults.light,color=card.color||({media:'#2563EB',light:'#D97706',climate:'#0891B2',scenario:'#DB2777'})[card.kind];const parent=byId.get(card.parent);if(parent){id=parent.id;name=parent.name;color=parent.color||'#64748B';const outer=byId.get(parent.parent),path=outer?`${outer.name} / ${name}`:name;if(new TextEncoder().encode(path).length<97)name=path;}let g=groups.findIndex(g=>g.id===id);if(g<0){g=groups.length;groups.push({id,name,color,members:[]});}const node={...card,group:g};groups[g].members.push(node);nodes.push(node);}
 const sizes=groups.map(g=>g.members.length);
 const {points: positions, centers}=layout(sizes);
 const midpoint=key=>positions.length?(Math.min(...positions.map(n=>n[key]))+Math.max(...positions.map(n=>n[key])))/2:0;
 const cx=midpoint('x'),cy=midpoint('y');
 let next=0,groupIndex=0,radius=0,minX=0,maxX=0,minY=0,maxY=0;
 for(const g of groups){
   const points=g.members.map(()=>{const p=positions[next++];return{x:p.x-cx,y:p.y-cy};});
   const xs=points.map(p=>p.x),ys=points.map(p=>p.y);
   const loX=Math.min(...xs),hiX=Math.max(...xs),loY=Math.min(...ys),hiY=Math.max(...ys);
   const anchor=centers[groupIndex++];g.x=anchor.x-cx;g.y=anchor.y-cy;
   g.width=g.contentWidth=hiX-loX+66;g.height=hiY-loY+66;
   g.members.forEach((n,i)=>{n.point=points[i];radius=Math.max(radius,Math.hypot(n.point.x,n.point.y));minX=Math.min(minX,n.point.x);maxX=Math.max(maxX,n.point.x);minY=Math.min(minY,n.point.y);maxY=Math.max(maxY,n.point.y);});
 }
 return{nodes,groups,fitZoom:clamp(140/(radius+40),.12,.85),minX,maxX,minY,maxY};
}
export function headers(groups, panX, panY, zoom, previous=-1, visible=true) {
  let nearest = -1, best = Infinity;
  groups.forEach((g,i)=>{
    const p = project(g,panX,panY,zoom);
    const score = Math.hypot(p.x-180,p.y-180)-(i===previous?14:0);
    if (score<best) { best=score; nearest=i; }
  });
  return groups.map((g,i)=>({id:g.id,name:g.name,x:180,y:316,width:184,visible:visible&&i===nearest,opacity:1}));
}
export class ScaleCache{constructor(capacity=24){this.capacity=capacity;this.entries=new Map();this.hits=0;this.misses=0;}get(key,build){if(this.entries.has(key)){const value=this.entries.get(key);this.entries.delete(key);this.entries.set(key,value);this.hits++;return value;}this.misses++;const value=build();if(this.entries.size>=this.capacity)this.entries.delete(this.entries.keys().next().value);this.entries.set(key,value);return value;}clear(){this.entries.clear();}}
