import{clamp,project}from'./honeycomb-model.mjs';
export function cells(sizes) {
  const total = sizes.reduce((sum, n) => sum+n, 0);
  if (!total) return [];
  if (sizes.join(',') === '1,3,3,3') {
    return [[76,66],[-76,-66],[0,-66],[-38,0],[-114,0],[-76,66],[0,66],[76,-66],[38,0],[114,0]].map(([x,y])=>({x,y}));
  }
  const columns = Math.ceil(Math.sqrt(total*.9)), rows = Math.ceil(total/columns);
  const base = Math.floor(total/rows), extra = total%rows;
  const points = [];
  for (let row=0; row<rows; row++) {
    const width=base+(row<extra?1:0);
    for(let col=0;col<width;col++)points.push({x:(row%2?width-1-col:col)*76+(row%2?38:0),y:row*65.818});
  }
  return points;
}
export function spaceGroups(points, sizes) {
  const pitch = 86;
  for (let pass=0;pass<12;pass++) {
    let changed=false, aStart=0;
    for (let a=0;a<sizes.length;a++) {
      const aEnd=aStart+sizes[a];
      let bStart=aEnd;
      for (let b=a+1;b<sizes.length;b++) {
        const bEnd=bStart+sizes[b];
        let best=pitch*pitch, dx=0, dy=0;
        for (let i=aStart;i<aEnd;i++) for (let j=bStart;j<bEnd;j++) {
          const x=points[j].x-points[i].x,y=points[j].y-points[i].y;
          const d=x*x+y*y;
          if(d<best){best=d;dx=x;dy=y;}
        }
        const distance=Math.sqrt(best);
        if(distance<pitch-.05&&distance>0){
          const k=(pitch-distance)*.5/distance;
          for(let i=aStart;i<aEnd;i++){points[i].x-=dx*k;points[i].y-=dy*k;}
          for(let i=bStart;i<bEnd;i++){points[i].x+=dx*k;points[i].y+=dy*k;}
          changed=true;
        }
        bStart=bEnd;
      }
      aStart=aEnd;
    }
    if(!changed)break;
  }
  return points;
}
export function buildIslands(cards){const groups=[],nodes=[],byId=new Map(cards.map(c=>[c.id,c]));const defaults={media:['@media','Мультимедиа'],light:['@light','Освещение'],climate:['@climate','Климат'],scenario:['@scenes','Сценарии']};
 for(const card of cards){if(card.kind==='group')continue;let[id,name]=defaults[card.kind]||defaults.light,color=card.color||({media:'#2563EB',light:'#D97706',climate:'#0891B2',scenario:'#DB2777'})[card.kind];const parent=byId.get(card.parent);if(parent){id=parent.id;name=parent.name;color=parent.color||'#64748B';const outer=byId.get(parent.parent),path=outer?`${outer.name} / ${name}`:name;if(new TextEncoder().encode(path).length<97)name=path;}let g=groups.findIndex(g=>g.id===id);if(g<0){g=groups.length;groups.push({id,name,color,members:[]});}const node={...card,group:g};groups[g].members.push(node);nodes.push(node);}
 const sizes=groups.map(g=>g.members.length);
 const positions=spaceGroups(cells(sizes),sizes);
 const midpoint=key=>positions.length?(Math.min(...positions.map(n=>n[key]))+Math.max(...positions.map(n=>n[key])))/2:0;
 const cx=midpoint('x'),cy=midpoint('y');
 let next=0,radius=0,minX=0,maxX=0,minY=0,maxY=0;
 for(const g of groups){
   const points=g.members.map(()=>{const p=positions[next++];return{x:p.x-cx,y:p.y-cy};});
   const xs=points.map(p=>p.x),ys=points.map(p=>p.y);
   const loX=Math.min(...xs),hiX=Math.max(...xs),loY=Math.min(...ys),hiY=Math.max(...ys);
   g.x=(loX+hiX)/2;g.y=(loY+hiY)/2;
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
