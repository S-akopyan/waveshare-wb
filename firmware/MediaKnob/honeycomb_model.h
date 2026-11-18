#pragma once
#include <math.h>
namespace Honeycomb {
struct Point{float x,y;};
struct Bubble{float x,y,size;};
inline float clamp(float v,float lo,float hi){return fmaxf(lo,fminf(hi,v));}
inline Point position(int index){
  if(index<=0)return{0,0};int ring=1;while(index>3*ring*(ring+1))ring++;
  int offset=index-(1+3*(ring-1)*ring),q=ring,r=0;
  // Start on the right corner and walk counterclockwise around each ring.
  q=ring;r=-ring;
  const int aq[6]={0,-1,-1,0,1,1},ar[6]={1,1,0,-1,-1,0};
  for(int side=0;side<6;side++){int n=offset<ring?offset:ring;q+=aq[side]*n;r+=ar[side]*n;offset-=n;if(!offset)break;}
  return{(q+r*.5f)*76.f,r*65.81793f};
}
inline Bubble project(Point p,float panX,float panY,float zoom){
  float x=(p.x+panX)*zoom,y=(p.y+panY)*zoom,d=hypotf(x,y),t=clamp((d-60)/160.f,0,1),smooth=t*t*(3-2*t);
  float compact=1-.15f*smooth;
  return{180+x*compact,180+y*compact,clamp(66*zoom*(1-.58f*smooth),7,112)};
}
inline bool contains(Bubble b,float x,float y){float dx=x-b.x,dy=y-b.y;return dx*dx+dy*dy<=b.size*b.size*.25f;}
inline float groupLens(float zoom){float t=clamp((zoom-.92f)/.58f,0,1);return t*t*(3-2*t);}
inline Bubble projectGrouped(Point point,Point center,Bubble anchor,float panX,float panY,float zoom,float emphasis){
  auto bubble=project(point,panX,panY,zoom);
  const float lens=groupLens(zoom), focus=lens*emphasis;
  const float quietSize=bubble.size*(1-.34f*lens);
  const float uniformSize=clamp(66*zoom,7,112);
  bubble.x+=(anchor.x+(point.x-center.x)*zoom-bubble.x)*focus;
  bubble.y+=(anchor.y+(point.y-center.y)*zoom-bubble.y)*focus;
  bubble.size=quietSize+(uniformSize-quietSize)*focus;
  return bubble;
}
inline float springStep(float &position,float &velocity,float lo,float hi,float dt){
  float target=clamp(position,lo,hi),force=(target-position)*85;
  velocity=(velocity+force*dt)*expf(-7.5f*dt);position+=velocity*dt;
  if(fabsf(velocity)<.06f&&fabsf(position-target)<.03f){position=target;velocity=0;}
  return position;
}
}
