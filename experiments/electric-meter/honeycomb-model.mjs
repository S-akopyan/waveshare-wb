export const clamp=(v,lo,hi)=>Math.max(lo,Math.min(hi,v));
export function position(index){if(index<=0)return{x:0,y:0};let ring=1;while(index>3*ring*(ring+1))ring++;let offset=index-(1+3*(ring-1)*ring),q=ring,r=-ring;const dq=[0,-1,-1,0,1,1],dr=[1,1,0,-1,-1,0];for(let side=0;side<6;side++){const n=Math.min(offset,ring);q+=dq[side]*n;r+=dr[side]*n;offset-=n;if(!offset)break;}return{x:(q+r*.5)*76,y:r*65.81793};}
export function project(p,panX,panY,zoom){const x=(p.x+panX)*zoom,y=(p.y+panY)*zoom,d=Math.hypot(x,y),t=clamp((d-60)/160,0,1),smooth=t*t*(3-2*t),compact=1-.15*smooth;return{x:180+x*compact,y:180+y*compact,size:clamp(66*zoom*(1-.58*smooth),7,112)};}
export function groupLens(zoom) {
  const t=clamp((zoom-.92)/.58,0,1);
  return t*t*(3-2*t);
}
export function projectGrouped(point, center, anchor, panX, panY, zoom, emphasis) {
  const bubble=project(point,panX,panY,zoom);
  const lens=groupLens(zoom), focus=lens*emphasis;
  const quietSize=bubble.size*(1-.34*lens);
  return {
    x:bubble.x+(anchor.x+(point.x-center.x)*zoom-bubble.x)*focus,
    y:bubble.y+(anchor.y+(point.y-center.y)*zoom-bubble.y)*focus,
    size:quietSize+(clamp(66*zoom,7,112)-quietSize)*focus,
  };
}
export function hit(items,x,y){if(Math.hypot(x-180,y-180)>178)return-1;let best=-1,size=0;items.forEach((b,i)=>{if(b.size>size&&Math.hypot(x-b.x,y-b.y)<=b.size*.5){best=i;size=b.size;}});return best;}
export function spring(position,velocity,lo,hi,dt){const target=clamp(position,lo,hi);velocity=(velocity+(target-position)*85*dt)*Math.exp(-7.5*dt);position+=velocity*dt;if(Math.abs(velocity)<.06&&Math.abs(position-target)<.03){position=target;velocity=0;}return[position,velocity];}
