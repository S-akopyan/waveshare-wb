#include "honeycomb.h"
#include "honeycomb_model.h"
#include "honeycomb_pixels.h"
#include "island_layout.h"
#include "widget_bsp.h"
#include "widget_icons.h"
#include "power_bsp.h"
#include "lcd_bsp.h"
#include "media_view.h"
#include "overview_perf.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <string.h>
LV_FONT_DECLARE(media_font_18);
LV_FONT_DECLARE(overview_font_16);
LV_FONT_DECLARE(overview_font_22);

OverviewPerfFrame overviewPerfFrames[OverviewPerfCapacity];
int overviewPerfCurrent = -1;

namespace {
int perfCount;
uint32_t perfStart, perfFinished, perfCacheUs, perfMisses;
bool perfRunning,perfCrossing,manualArmed,manualRunning;
uint32_t manualMotionAt;
int crossFrom,crossTo;
constexpr int Capacity=WidgetCardLimit,SpriteSize=112;
constexpr int GroupCapacity=Capacity,LargeSlots=24,SmallSlots=64,SmallSize=76,CacheSlots=LargeSlots+SmallSlots;
constexpr size_t CachePixels=LargeSlots*SpriteSize*SpriteSize+SmallSlots*SmallSize*SmallSize;
struct Node{char id[25],name[49],parent[25],icon[25];uint32_t color;int8_t meter,profileIndex,group;WidgetKind kind;const WidgetGlyph *art;Honeycomb::Point point;};
struct Group{char id[25],name[97];uint32_t color;Honeycomb::Point center;float width,height,contentWidth;int members;lv_area_t titleArea;bool titleVisible;lv_opa_t opacity;};
struct Scaled{int node,diameter;uint32_t stamp;};
Group *groups;int groupCount,pressedGroup=-1,focusedGroup=-1;float fitZoom=.5f;
float groupEmphasis[GroupCapacity];
lv_obj_t *titlePanel, *groupTitle, *closeRoomTitle; int titleGroup=-1, titleDevice=-1, renderedTitle=-1;
Scaled scaled[CacheSlots];lv_color_t *scaledPixels;uint8_t *scaledLeft,*scaledRight;uint32_t cacheHits,cacheMisses,cacheBuildUs,cacheUse;
uint8_t *nativeLeft,*nativeRight;
bool focusActive;float focusX,focusY;
Node *nodes;Honeycomb::Bubble *bubbles;int count,visibleCount,pressed=-1,opening=-1;
lv_obj_t *overviewScreen,*root,*image,*caption;lv_img_dsc_t frameDesc;lv_color_t *frame,*sprites;
void (*onOpen)(int,const char *);void (*onBack)();
bool shown,dirty,dragged,contact,allocationOk;uint32_t generation,lastStep,lastDraw,frames,renderUs,contactAt,openingAt,showAt;
uint32_t openingFrames,openingPeakUs,openingArcFrames;
bool colorsDirty, lastDrawInMotion;
float lastPaintPanX, lastPaintPanY;
lv_obj_t *arcCanvas;
float panX,panY,zoom=.94f,targetZoom=.94f,vx,vy,lastX,lastY,downX,downY,pressProgress,openingPanX,openingPanY,openingZoom;
float minX,maxX,minY,maxY;uint32_t moveAt;
int16_t inkLeft[360],inkRight[360];
inline void markInk(int y,int from,int to){
  if(from>to)return;
  if(from<inkLeft[y])inkLeft[y]=from;
  if(to>inkRight[y])inkRight[y]=to;
}
int16_t circleLeft[360],circleRight[360];
int8_t ringOuter[62],ringInner[62]; int ringRadius=-1;
lv_area_t lastPaintArea={0,0,359,359};lv_opa_t imageOpacity=LV_OPA_COVER;
void copy(char *dst,const char *src,size_t n){strlcpy(dst,src?src:"",n);}
uint32_t expandNative(lv_color_t color);
inline lv_color_t sample(const lv_color_t *sprite,int u,int v,unsigned brightness);
void invalidateScaled(int index){for(auto &slot:scaled)if(slot.node==index)slot.node=-1;}
void rowBounds(const lv_color_t *row,int size,uint8_t &left,uint8_t &right){
  int a=0,b=size-1;
  while(a<size&&!row[a].full)a++;
  while(b>a&&!row[b].full)b--;
  left=a<size?a:255;
  right=b;
}
void makeSprite(int index){
  invalidateScaled(index);
  auto *pixels=sprites+index*SpriteSize*SpriteSize;const auto &n=nodes[index];
  int red=(n.color>>16)&255,green=(n.color>>8)&255,blue=n.color&255;
  constexpr float center=(SpriteSize-1)*.5f;
  constexpr uint8_t dither[16]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
  for(int y=0;y<SpriteSize;y++)for(int x=0;x<SpriteSize;x++){
    float a=Honeycomb::clamp(center-.2f-hypotf(x-center,y-center),0,1),shade=1.10f-.23f*y/(SpriteSize-1);
    const float threshold=(dither[(y%4)*4+x%4]+.5f)/16.f;
    auto channel=[&](int v,int levels,int shift){
      return (uint8_t)((int)fminf(levels,floorf(fminf(255,v*shade)*a*levels/255.f+threshold))<<shift);
    };
    pixels[y*SpriteSize+x]=lv_color_make(channel(red,31,3),channel(green,63,2),channel(blue,31,3));
  }
  const auto *g=nodes[index].art=widgetCardGlyph(*widgetOverviewCard(n.profileIndex));float cx=g?(g->minX+g->maxX)*.5f:0,cy=g?(g->minY+g->maxY)*.5f:0;
  for(int line=0;g&&line<g->count;line++){auto &stroke=g->strokes[line];
    for(int p=1;p<stroke.count;p++){
      float ax=center+(stroke.points[(p-1)*2]-cx)*1.58f,ay=center+(stroke.points[(p-1)*2+1]-cy)*1.58f;
      float bx=center+(stroke.points[p*2]-cx)*1.58f,by=center+(stroke.points[p*2+1]-cy)*1.58f,dx=bx-ax,dy=by-ay,len=dx*dx+dy*dy;
      for(int y=fmaxf(0,floorf(fminf(ay,by)-3));y<=fminf(SpriteSize-1,ceilf(fmaxf(ay,by)+3));y++)
      for(int x=fmaxf(0,floorf(fminf(ax,bx)-3));x<=fminf(SpriteSize-1,ceilf(fmaxf(ax,bx)+3));x++){
        float t=len?Honeycomb::clamp(((x-ax)*dx+(y-ay)*dy)/len,0,1):0;
        float alpha=Honeycomb::clamp(2.4f-hypotf(x-ax-t*dx,y-ay-t*dy),0,1);
        if(alpha>0)pixels[y*SpriteSize+x]=lv_color_mix(lv_color_hex(0xFFFFFF),pixels[y*SpriteSize+x],(lv_opa_t)(alpha*255));
      }
    }
  }
  if(nativeLeft)for(int y=0;y<SpriteSize;y++){
    int offset=index*SpriteSize+y;
    rowBounds(pixels+y*SpriteSize,SpriteSize,nativeLeft[offset],nativeRight[offset]);
  }
}
int groupFor(const char *id,const char *name,uint32_t color){
  for(int i=0;i<groupCount;i++)if(!strcmp(groups[i].id,id))return i;
  if(groupCount>=GroupCapacity)return 0;int i=groupCount++;groups[i]={};copy(groups[i].id,id,25);copy(groups[i].name,name,97);groups[i].color=color;groups[i].opacity=255;return i;
}
const WidgetCard *findProfile(const char *id){for(int i=0;i<widgetOverviewCount();i++){auto *card=widgetOverviewCard(i);if(!strcmp(card->id,id))return card;}return nullptr;}
void arrangeGroups(){
  int sizes[GroupCapacity];
  Islands::Cell cells[Capacity];
  for(int g=0;g<groupCount;g++)sizes[g]=groups[g].members;
  Islands::Cell anchors[GroupCapacity];
  float radii[GroupCapacity];
  Islands::cells(sizes,groupCount,cells,anchors,radii);
  float left=0,right=0,top=0,bottom=0;
  if(count)left=right=cells[0].x,top=bottom=cells[0].y;
  for(int i=1;i<count;i++){
    left=fminf(left,cells[i].x);right=fmaxf(right,cells[i].x);
    top=fminf(top,cells[i].y);bottom=fmaxf(bottom,cells[i].y);
  }
  minX=maxX=minY=maxY=0;
  float radius=0;
  int next=0;
  for(int g=0;g<groupCount;g++){
    float loX=1e6f,hiX=-1e6f,loY=1e6f,hiY=-1e6f;
    for(int i=0;i<count;i++)if(nodes[i].group==g){
      const auto cell=cells[next++];
      auto &p=nodes[i].point;
      p={cell.x-(left+right)*.5f, cell.y-(top+bottom)*.5f};
      loX=fminf(loX,p.x);hiX=fmaxf(hiX,p.x);
      loY=fminf(loY,p.y);hiY=fmaxf(hiY,p.y);
    }
    auto &group=groups[g];
    group.center={anchors[g].x-(left+right)*.5f,anchors[g].y-(top+bottom)*.5f};
    group.contentWidth=group.width=hiX-loX+66;group.height=hiY-loY+66;
    for(int i=0;i<count;i++)if(nodes[i].group==g){
      const auto &p=nodes[i].point;
      minX=fminf(minX,p.x);maxX=fmaxf(maxX,p.x);minY=fminf(minY,p.y);maxY=fmaxf(maxY,p.y);
      radius=fmaxf(radius,hypotf(p.x,p.y));
    }
  }
  fitZoom=Honeycomb::clamp(140/(radius+40),.12f,.85f);
}
void rebuild(){
  contact=false;dragged=true;pressed=opening=-1;focusActive=false;vx=vy=0;
  if(caption)lv_obj_add_flag(caption,LV_OBJ_FLAG_HIDDEN);
  bool first=generation==0;groupCount=0;titleGroup=titleDevice=renderedTitle=-1;focusedGroup=pressedGroup=-1;for(auto &slot:scaled)slot.node=-1;
  memset(groupEmphasis,0,sizeof(groupEmphasis));
  count=0;
  for(int i=0;i<widgetOverviewCount()&&count<Capacity;i++){
    auto *card=widgetOverviewCard(i);if(card->kind==WidgetKind::Group)continue;
    const char *gid=card->kind==WidgetKind::Media?"@media":card->kind==WidgetKind::Light?"@light":card->kind==WidgetKind::Climate?"@climate":"@scenes";
    const char *title=card->kind==WidgetKind::Media?"Мультимедиа":card->kind==WidgetKind::Light?"Освещение":card->kind==WidgetKind::Climate?"Климат":"Сценарии";
    uint32_t color=widgetOverviewColor(i);char path[97];
    if(card->parent[0]){auto *parent=findProfile(card->parent);if(parent){gid=parent->id;title=parent->name;color=parent->customColor?parent->color:0x64748B;auto *outer=parent->parent[0]?findProfile(parent->parent):nullptr;if(outer&&strlen(outer->name)+strlen(parent->name)+3<sizeof(path)){snprintf(path,sizeof(path),"%s / %s",outer->name,parent->name);title=path;}}}
    int g=groupFor(gid,title,color);groups[g].members++;
    auto &n=nodes[count++];n={};copy(n.id,card->id,25);copy(n.name,card->name,49);copy(n.parent,card->parent,25);copy(n.icon,card->icon,25);n.color=widgetOverviewColor(i);n.meter=-1;n.profileIndex=i;n.group=g;n.kind=card->kind;
  }
  arrangeGroups();for(int i=0;i<count;i++)makeSprite(i);
  if(first){zoom=targetZoom=fitZoom;panX=panY=0;}
  generation=widgetOverviewGeneration();dirty=true;
  panX=Honeycomb::clamp(panX,-maxX,-minX);panY=Honeycomb::clamp(panY,-maxY,-minY);
}
void project(){
  Honeycomb::Bubble anchors[GroupCapacity];
  int nearest=-1;
  float best=1e9f;
  for(int g=0;g<groupCount;g++){
    auto &p=anchors[g];p=Honeycomb::project(groups[g].center,panX,panY,zoom);
    const float d=hypotf(p.x-180,p.y-180);
    const float score=d-(g==titleGroup?14:0);
    if(score<best){best=score;nearest=g;}
    groups[g].titleVisible=false;
    groups[g].titleArea={0,0,0,0};
  }
  if(pressedGroup<0)titleGroup=nearest;
  for(int i=0;i<count;i++){
    const auto &node=nodes[i];const int g=node.group;
    bubbles[i]=Honeycomb::projectGrouped(node.point,groups[g].center,anchors[g],panX,panY,zoom,groupEmphasis[g]);
  }
  // Keep the close-up device name within the active group.
  int device=-1;
  if(zoom>=(titleDevice>=0?1.52f:1.65f)&&pressedGroup<0){
    float bestDevice=128;
    for(int i=0;i<count;i++)if(nodes[i].group==titleGroup){
      const auto &b=bubbles[i];
      const float distance=hypotf(b.x-180,b.y-180);
      const float score=distance-(i==titleDevice?12:0);
      if(distance<=128&&score<bestDevice){bestDevice=score;device=i;}
    }
  }
  titleDevice=device;
  if(titleGroup>=0&&titleDevice<0&&opening<0&&(pressed<0||dragged)){
    groups[titleGroup].titleVisible=true;
    groups[titleGroup].titleArea={72,293,287,327};
  }
}
void updateTitles(){
  const bool showDevice=titleDevice>=0&&opening<0&&(pressed<0||dragged);
  if(!showDevice&&(titleGroup<0||!groups[titleGroup].titleVisible)){
    lv_obj_add_flag(titlePanel,LV_OBJ_FLAG_HIDDEN);
    return;
  }
  const int key=showDevice ? GroupCapacity+titleDevice : titleGroup;
  if(renderedTitle!=key){
    const int size=widgetOverviewTextSize();
    const lv_font_t *primary=size==22 ? &overview_font_22 : size==16 ? &overview_font_16 : &media_font_18;
    const lv_font_t *secondary=size==22 ? &media_font_18 : &overview_font_16;
    const int top=showDevice ? 272 : 293;
    const int primaryY=showDevice ? 4 + secondary->line_height : (35-primary->line_height)/2;
    lv_obj_set_pos(titlePanel,72,top);
    lv_obj_set_size(titlePanel,216,328-top);
    lv_obj_set_pos(groupTitle,8,primaryY);
    lv_obj_set_size(groupTitle,200,primary->line_height);
    lv_obj_set_style_text_font(groupTitle,primary,0);
    lv_label_set_text(groupTitle,showDevice ? nodes[titleDevice].name : groups[titleGroup].name);
    if(showDevice){
      lv_obj_set_style_text_font(closeRoomTitle,secondary,0);
      lv_obj_set_size(closeRoomTitle,200,secondary->line_height);
      lv_label_set_text(closeRoomTitle,groups[nodes[titleDevice].group].name);
      lv_obj_clear_flag(closeRoomTitle,LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(closeRoomTitle,LV_OBJ_FLAG_HIDDEN);
    renderedTitle=key;
  }
  lv_obj_clear_flag(titlePanel,LV_OBJ_FLAG_HIDDEN);
}
int hitGroup(float x,float y){
  if(titleGroup<0||!groups[titleGroup].titleVisible)return -1;
  const auto &area=groups[titleGroup].titleArea;
  return x>=area.x1&&x<=area.x2&&y>=area.y1&&y<=area.y2?titleGroup:-1;
}
void focusGroup(int g){if(g<0||g>=groupCount)return;focusedGroup=g;focusActive=true;targetZoom=Honeycomb::clamp(260/fmaxf(groups[g].contentWidth,groups[g].height),.35f,1.8f);focusX=-groups[g].center.x;focusY=-groups[g].center.y;vx=vy=0;dirty=true;powerHaptic();}
int hit(float x,float y){
  if(hypotf(x-180,y-180)>178)return -1;int best=-1;float size=0;
  for(int i=0;i<count;i++)if(bubbles[i].size>size&&Honeycomb::contains(bubbles[i],x,y)){best=i;size=bubbles[i].size;}return best;
}
void press(float x,float y){
  if(opening>=0)return;project();focusActive=false;contact=true;dragged=hypotf(vx,vy)>60;vx=vy=0;pressedGroup=hitGroup(x,y);pressed=pressedGroup<0?hit(x,y):-1;downX=lastX=x;downY=lastY=y;contactAt=moveAt=millis();dirty=true;
  if(pressed>=0){lv_label_set_text(caption,nodes[pressed].name);lv_obj_clear_flag(caption,LV_OBJ_FLAG_HIDDEN);}
}
void move(float x,float y){
  if(!contact)return;float dx=x-lastX,dy=y-lastY;uint32_t now=millis();
  if(hypotf(x-downX,y-downY)>=8)dragged=true;
  if(dragged){focusedGroup=-1;focusActive=false;float dt=fmaxf(.008f,fminf(.1f,(now-moveAt)/1000.f));panX+=dx/fmaxf(.12f,zoom);panY+=dy/fmaxf(.12f,zoom);vx=.6f*vx+.4f*dx/(zoom*dt);vy=.6f*vy+.4f*dy/(zoom*dt);lv_obj_add_flag(caption,LV_OBJ_FLAG_HIDDEN);dirty=true;}
  lastX=x;lastY=y;moveAt=now;
}
void choose(int index){
  if(index<0||index>=count)return;
  auto &n=nodes[index];
  if(n.meter<0&&n.kind==WidgetKind::Group){
    float x=n.point.x,y=n.point.y;int items=1;
    for(int i=0;i<count;i++)if(!strcmp(nodes[i].parent,n.id)){x+=nodes[i].point.x;y+=nodes[i].point.y;items++;}
    panX=-x/items;panY=-y/items;targetZoom=1.25f;vx=vy=0;dirty=true;powerHaptic();return;
  }
  openingFrames=openingPeakUs=openingArcFrames=0;opening=index;openingAt=millis();openingPanX=panX;openingPanY=panY;openingZoom=zoom;vx=vy=0;powerHaptic();dirty=true;
  lcd_queue_full_refresh(false);
}
void release(float x,float y){
  if(!contact)return;move(x,y);contact=false;uint32_t duration=millis()-contactAt;
  if(!dragged&&duration>=30&&duration<=500&&pressed>=0&&hit(x,y)==pressed)choose(pressed);
  else if(!dragged&&duration>=30&&duration<=500&&pressedGroup>=0&&hitGroup(x,y)==pressedGroup)focusGroup(pressedGroup);
  else if(!dragged&&duration>650&&pressed<0&&pressedGroup<0&&onBack){honeycombHide();onBack();}
  pressed=pressedGroup=-1;lv_obj_add_flag(caption,LV_OBJ_FLAG_HIDDEN);dirty=true;
}
void finishManualTrace(){
  if(!manualRunning)return;
  manualRunning=false;perfRunning=false;perfFinished=millis();
  if(perfCount<12)manualArmed=true;
}
void touch(lv_event_t *e){auto *input=lv_indev_get_act();if(!input)return;lv_point_t p;lv_indev_get_point(input,&p);
  switch(lv_event_get_code(e)){
    case LV_EVENT_PRESSED:press(p.x,p.y);break;
    case LV_EVENT_PRESSING:{
      const bool moved=p.x!=lastX||p.y!=lastY;
      move(p.x,p.y);
      if(dragged&&moved){
        manualMotionAt=(uint32_t)esp_timer_get_time();
        if(manualArmed && (!perfFinished || millis()-perfFinished>=250)){
          manualRunning=perfRunning=true;manualArmed=false;perfCount=0;overviewPerfCurrent=-1;
        }
      }
      break;
    }
    case LV_EVENT_RELEASED:finishManualTrace();release(p.x,p.y);break;
    case LV_EVENT_PRESS_LOST:
      finishManualTrace();contact=false;pressed=pressedGroup=-1;lv_obj_add_flag(caption,LV_OBJ_FLAG_HIDDEN);dirty=true;break;
    default:break;
  }
}
bool armManualTrace(){
  if(perfRunning||(perfFinished&&millis()-perfFinished<250))return false;
  manualArmed=true;perfCount=0;return true;
}

uint32_t expandNative(lv_color_t color){
  uint16_t value=color.full;
#if LV_COLOR_16_SWAP
  value=uint16_t((value>>8)|(value<<8));
#endif
  return Honeycomb::expand565(value);
}
inline __attribute__((always_inline)) lv_color_t sample(const lv_color_t *sprite,int u,int v,unsigned brightness){
  int ix=u>>8,iy=v>>8,jx=ix<SpriteSize-1?ix+1:ix,jy=iy<SpriteSize-1?iy+1:iy;
  unsigned ax=(u&255)>>3,ay=(v&255)>>3;
  uint32_t a=Honeycomb::mixPacked565(expandNative(sprite[iy*SpriteSize+ix]),expandNative(sprite[iy*SpriteSize+jx]),ax);
  uint32_t b=Honeycomb::mixPacked565(expandNative(sprite[jy*SpriteSize+ix]),expandNative(sprite[jy*SpriteSize+jx]),ax);
  uint32_t packed=Honeycomb::mixPacked565(a,b,ay);
  if(brightness<32)packed=((packed*brightness)>>5)&0x07E0F81F;
  uint16_t value=Honeycomb::compact565(packed);
#if LV_COLOR_16_SWAP
  value=uint16_t((value>>8)|(value<<8));
#endif
  lv_color_t result;result.full=value;return result;
}
int cacheStride(int slot){return slot<LargeSlots?SpriteSize:SmallSize;}
lv_color_t *cacheImage(int slot){
  if(slot<LargeSlots)return scaledPixels+slot*SpriteSize*SpriteSize;
  return scaledPixels+LargeSlots*SpriteSize*SpriteSize+(slot-LargeSlots)*SmallSize*SmallSize;
}
int scaledLookup(int node,int diameter,int first,int last){
  for(int s=first;s<last;s++){
    const int owner=scaled[s].node;
    if(owner<0||scaled[s].diameter!=diameter)continue;
    if(owner==node||(nodes[owner].art==nodes[node].art&&nodes[owner].color==nodes[node].color))return s;
  }
  return -1;
}
int nearbyScaled(int node, int diameter)
{
  int closest = -1, distance = 9;
  for (int slot = 0; slot < CacheSlots; ++slot) {
    const int owner = scaled[slot].node;
    if (owner < 0 || (owner != node &&
        (nodes[owner].art != nodes[node].art || nodes[owner].color != nodes[node].color))) continue;
    const int gap = abs(scaled[slot].diameter - diameter);
    if (gap < distance) { distance = gap; closest = slot; }
  }
  return closest;
}
__attribute__((optimize("O3"))) int scaledGet(int node,int diameter,bool create){
  if(!scaledPixels||diameter<20||diameter>=SpriteSize)return -1;
  const int first=diameter<=SmallSize?LargeSlots:0,last=diameter<=SmallSize?CacheSlots:LargeSlots;
  int s=scaledLookup(node,diameter,first,last);
  if(s>=0){scaled[s].stamp=++cacheUse;cacheHits++;return s;}
  if(!create)return -1;
  cacheMisses++;uint64_t start=esp_timer_get_time();s=first;
  for(int i=first;i<last;i++){
    if(scaled[i].node<0){s=i;break;}
    if(cacheUse-scaled[i].stamp>cacheUse-scaled[s].stamp)s=i;
  }
  const int stride=cacheStride(s);
  auto *target=cacheImage(s);
  auto *left=scaledLeft+s*SpriteSize,*right=scaledRight+s*SpriteSize;
  const auto *source=sprites+node*SpriteSize*SpriteSize;
  uint8_t positions[SpriteSize],weights[SpriteSize];
  for(int i=0;i<diameter;i++){
    const int coordinate=i*(SpriteSize-1)*256/(diameter-1);
    positions[i]=coordinate>>8;
    weights[i]=(coordinate&255)>>3;
  }
  // Reuse adjacent expanded source rows in internal RAM. The horizontal and
  // vertical interpolation still round in the same order as sample().
  uint32_t expanded[2][SpriteSize+1];
  int expandedY[2]={-1,-1};
  auto sourceRow=[&](int y){
    int slot=y&1;
    if(expandedY[slot]!=y){
      const auto *pixels=source+y*SpriteSize;
      for(int x=0;x<SpriteSize;x++)expanded[slot][x]=expandNative(pixels[x]);
      expanded[slot][SpriteSize]=expanded[slot][SpriteSize-1];
      expandedY[slot]=y;
    }
    return expanded[slot];
  };
  for(int y=0;y<diameter;y++){
    lv_color_t row[SpriteSize];
    if(diameter<40){
      const int v=(positions[y]<<8)|(weights[y]<<3);
      for(int x=0;x<diameter;x++)row[x]=sample(source,(positions[x]<<8)|(weights[x]<<3),v,32);
    }else{
      const auto *upper=sourceRow(positions[y]);
      const auto *lower=sourceRow(min((int)positions[y]+1,SpriteSize-1));
      for(int x=0;x<diameter;x++){
        const int ix=positions[x];
        const auto top=Honeycomb::mixPacked565(upper[ix],upper[ix+1],weights[x]);
        const auto bottom=Honeycomb::mixPacked565(lower[ix],lower[ix+1],weights[x]);
        uint16_t value=Honeycomb::compact565(Honeycomb::mixPacked565(top,bottom,weights[y]));
#if LV_COLOR_16_SWAP
        value=uint16_t((value>>8)|(value<<8));
#endif
        row[x].full=value;
      }
    }
    memcpy(target+y*stride,row,diameter*sizeof(lv_color_t));
    rowBounds(row,diameter,left[y],right[y]);
  }
  scaled[s]={node,diameter,++cacheUse};cacheBuildUs=(uint32_t)(esp_timer_get_time()-start);
  if(perfRunning){perfCacheUs+=cacheBuildUs;perfMisses++;}
  return s;
}
__attribute__((optimize("O3"))) void draw(){
  perfCacheUs=perfMisses=0;
  uint64_t start=esp_timer_get_time();lastDraw=millis();
  for(int y=0;y<360;y++){
    if(inkLeft[y]<=inkRight[y])
      memset(frame+y*360+inkLeft[y],0,(inkRight[y]-inkLeft[y]+1)*sizeof(lv_color_t));
    inkLeft[y]=360;inkRight[y]=-1;
  }
  project();visibleCount=0;
  lv_area_t paintArea={359,359,0,0};bool painted=false;
  if(titleDevice>=0&&opening<0&&(pressed<0||dragged)){
    const auto &b=bubbles[titleDevice];
    const int radius=(int)lroundf(b.size*.5f)+5,inner=radius-2;
    const int cx=(int)lroundf(b.x),cy=(int)lroundf(b.y);
    const int left=max(0,cx-radius),right=min(359,cx+radius);
    const int top=max(0,cy-radius),bottom=min(359,cy+radius);
    if(left<=right&&top<=bottom){
      const auto ink=lv_color_hex(0xB4B4C0);
      if(radius!=ringRadius){
        for(int dy=0;dy<=radius;dy++){
          ringOuter[dy]=(int)sqrtf(radius*radius-dy*dy);
          ringInner[dy]=dy<inner?(int)ceilf(sqrtf(inner*inner-dy*dy))-1:-1;
        }
        ringRadius=radius;
      }
      for(int y=top;y<=bottom;y++){
        const int dy=abs(y-cy), outer=ringOuter[dy], hole=ringInner[dy];
        const int first=max(left,(int)circleLeft[y]),last=min(right,(int)circleRight[y]);
        auto span=[&](int from,int to){
          markInk(y,max(first,from),min(last,to));
          for(int x=max(first,from);x<=min(last,to);x++)frame[y*360+x]=ink;
        };
        if(hole<0)span(cx-outer,cx+outer);
        else{span(cx-outer,cx-hole-1);span(cx+hole+1,cx+outer);}
      }
      paintArea={(lv_coord_t)left,(lv_coord_t)top,(lv_coord_t)right,(lv_coord_t)bottom};
      painted=true;
    }
  }
  int order[Capacity], drawCount=0;
  for(int i=0;i<count;i++){
    if(i==opening)continue;
    const auto &bubble=bubbles[i];
    const float dx=bubble.x-180,dy=bubble.y-180;
    const float limit=180+bubble.size*.5f+4;
    if(dx*dx+dy*dy<=limit*limit)order[drawCount++]=i;
  }
  for(int i=1;i<drawCount;i++){int key=order[i],j=i-1;while(j>=0&&bubbles[order[j]].size>bubbles[key].size){order[j+1]=order[j];j--;}order[j+1]=key;}
  if(opening>=0)order[drawCount++]=opening;
  float entry=Honeycomb::clamp((millis()-showAt)/180.f,0,1);
  const bool panning=(contact&&dragged)||fabsf(vx)+fabsf(vy)>2.f ||
      fabsf(panX-lastPaintPanX)+fabsf(panY-lastPaintPanY)>.1f;
  lastPaintPanX=panX;lastPaintPanY=panY;
  bool groupChanging=false;
  for(int g=0;g<groupCount;g++){
    if(fabsf(groupEmphasis[g]-(g==titleGroup?1.f:0.f))>.006f){groupChanging=true;break;}
  }
  const bool inMotion=panning||groupChanging||fabsf(zoom-targetZoom)>.002f;
  lastDrawInMotion=inMotion;
  uint32_t cacheTime = 0;
  for(int k=0;k<drawCount;k++){int i=order[k];auto b=bubbles[i];float alpha=entry;
    if(opening>=0){float t=Honeycomb::clamp((millis()-openingAt)/200.f,0,1),ease=t*t*(3-2*t);if(i==opening){b.x+=(180-b.x)*ease;b.y+=(164-b.y)*ease;b.size+=(200-b.size)*ease;}else alpha*=1-ease;}
    if(i==pressed&&!dragged)b.size*=1-.08f*pressProgress;
    if(alpha<.01f)continue;
    int diameter=(int)lroundf(b.size);if(diameter<2)continue;
    const float dx=b.x-180,dy=b.y-180,limit=180+diameter*.5f;
    if(dx*dx+dy*dy>limit*limit)continue;
    visibleCount++;
    float shade=alpha*((i==pressed&&!dragged)?1-.15f*pressProgress:1);unsigned brightness=(unsigned)Honeycomb::clamp(lroundf(shade*32),0,32);
    const auto *sprite=sprites+i*SpriteSize*SpriteSize;
    const bool bounded = inMotion && opening<0 && brightness==32;
    // Quantize the cache key only. The projected diameter is independent of
    // the cached bitmap that supplies its pixels.
    const int cacheDiameter=bounded && zoom>=.55f && diameter!=SpriteSize
        ? (diameter>=48 ? ((diameter+4)&~7) : ((diameter+2)&~3)) : diameter;
    const auto beforeCache = cacheMisses;
    int cached=scaledGet(i,cacheDiameter,opening<0 && (!bounded || cacheTime < 4000));
    if (cacheMisses != beforeCache) cacheTime += cacheBuildUs;
    if (bounded && cached < 0 && diameter >= 20 && diameter < SpriteSize) {
      cached = nearbyScaled(i, diameter);
      if (cached >= 0) {
        scaled[cached].stamp = ++cacheUse;
      }
    }
    int left=(int)lroundf(b.x-diameter*.5f),top=(int)lroundf(b.y-diameter*.5f),map[224];
    const bool native=diameter==SpriteSize;
    const int stride=native?SpriteSize:cached>=0?cacheStride(cached):0;
    const auto *cachedImage=native?sprite:cached>=0?cacheImage(cached):nullptr;
    const uint8_t *lo=native?(nativeLeft?nativeLeft+i*SpriteSize:nullptr):cached>=0?scaledLeft+cached*SpriteSize:nullptr;
    const uint8_t *hi=native?(nativeRight?nativeRight+i*SpriteSize:nullptr):cached>=0?scaledRight+cached*SpriteSize:nullptr;
    uint32_t colorValue=nodes[i].color;bool bright=((colorValue>>16)&255)>=32||((colorValue>>8)&255)>=32||(colorValue&255)>=32;
    const bool resizeCached=cached>=0 && scaled[cached].diameter!=diameter;
    bool fast=lo&&brightness==32&&bright&&!resizeCached;
    const bool quickSample=bounded && !cachedImage;
    if(!cachedImage)for(int p=0;p<diameter;p++)map[p]=(p*(SpriteSize-1)*256)/(diameter-1);
    if(resizeCached){
      const int span=diameter-1,last=scaled[cached].diameter-1;
      for(int p=0;p<diameter;p++)map[p]=(p*last+span/2)/span;
    }
    int y1=top<0?0:top,y2=top+diameter-1;if(y2>359)y2=359;
    // During enlargement several output rows share the same source rows.
    static uint32_t horizontal[2][224];
    int sourceY[2]={-1,-1};
    auto filteredRow=[&](int sy){
      const int slot=sy&1;
      if(sourceY[slot]!=sy){
        const auto *src=sprite+sy*SpriteSize;
        for(int x=0;x<diameter;x++){
          const int u=map[x],ix=u>>8;
          horizontal[slot][x]=Honeycomb::mixPacked565(expandNative(src[ix]),expandNative(src[min(ix+1,SpriteSize-1)]),(u&255)>>3);
        }
        sourceY[slot]=sy;
      }
      return horizontal[slot];
    };
    for(int y=y1;y<=y2;y++){
      int x1=left<circleLeft[y]?circleLeft[y]:left,x2=left+diameter-1;if(x2>circleRight[y])x2=circleRight[y];int v=cachedImage?0:map[y-top];
      if(x1<=x2){markInk(y,x1,x2);painted=true;if(x1<paintArea.x1)paintArea.x1=x1;if(x2>paintArea.x2)paintArea.x2=x2;if(y<paintArea.y1)paintArea.y1=y;if(y>paintArea.y2)paintArea.y2=y;}
      if(i==opening && diameter>SpriteSize && brightness==32){
        const auto *upper=filteredRow(v>>8), *lower=filteredRow(min((v>>8)+1,SpriteSize-1));
        for(int x=x1;x<=x2;x++){
          uint16_t color=Honeycomb::compact565(Honeycomb::mixPacked565(upper[x-left],lower[x-left],(v&255)>>3));
#if LV_COLOR_16_SWAP
          color=__builtin_bswap16(color);
#endif
          if(color)frame[y*360+x].full=color;
        }
      }else if(fast){int row=y-top;if(lo[row]!=255){int a=x1>left+lo[row]?x1:left+lo[row],b=x2<left+hi[row]?x2:left+hi[row];if(a<=b)memcpy(frame+y*360+a,cachedImage+row*stride+a-left,(b-a+1)*sizeof(lv_color_t));}}
      else if(resizeCached){
        const auto *row=cachedImage+map[y-top]*stride;
        for(int x=x1;x<=x2;x++){
          const auto pixel=row[map[x-left]];
          if(pixel.full)frame[y*360+x]=pixel;
        }
      }
      else if(quickSample){
        const auto *row=sprite+((v+128)>>8)*SpriteSize;
        for(int x=x1;x<=x2;x++){
          const auto pixel=row[(map[x-left]+128)>>8];
          if(pixel.full)frame[y*360+x]=pixel;
        }
      }
      else for(int x=x1;x<=x2;x++){lv_color_t color;if(cachedImage){color=cachedImage[(y-top)*stride+x-left];if(brightness<32){uint32_t packed=((expandNative(color)*brightness)>>5)&0x07E0F81F;uint16_t value=Honeycomb::compact565(packed);
#if LV_COLOR_16_SWAP
        value=uint16_t((value>>8)|(value<<8));
#endif
        color.full=value;}}
        else color=sample(sprite,map[x-left],v,brightness);if(color.full)frame[y*360+x]=color;}
    }
  }
  if(opening>=0 && arcCanvas){
    int level;lv_color_t tint;
    const auto &node=nodes[opening];
    const bool show=node.kind==WidgetKind::Media ? mediaViewOpeningArc(level,tint) : widgetOpeningArc(node.profileIndex,level,tint);
    if(show){
      float t=Honeycomb::clamp((millis()-openingAt)/200.f,0,1);
      lv_draw_arc_dsc_t arc;lv_draw_arc_dsc_init(&arc);
      arc.width=8;arc.rounded=true;arc.opa=(lv_opa_t)lroundf(255*t*t*(3-2*t));
      arc.color=lv_color_hex(0x27272A);
      lv_canvas_draw_arc(arcCanvas,180,180,171,130,410,&arc);
      arc.color=tint;
      if(level>0)lv_canvas_draw_arc(arcCanvas,180,180,171,130,130+280*level/100,&arc);
      for(int y=8;y<=352;y++)markInk(y,8,352);
      painted=true;paintArea={0,0,359,359};openingArcFrames++;
    }
  }
  if(!painted)paintArea={180,180,180,180};
  lv_area_t changed={ (lv_coord_t)fminf(paintArea.x1,lastPaintArea.x1),(lv_coord_t)fminf(paintArea.y1,lastPaintArea.y1),(lv_coord_t)fmaxf(paintArea.x2,lastPaintArea.x2),(lv_coord_t)fmaxf(paintArea.y2,lastPaintArea.y2)};
  if(!lv_obj_has_flag(root,LV_OBJ_FLAG_HIDDEN)){
    if(lcd_queue_overview_base(frame,inkLeft,inkRight)){
      // LVGL composites the translucent label over its current background.
      const lv_area_t titleArea=!lv_obj_has_flag(caption,LV_OBJ_FLAG_HIDDEN) ? lv_area_t{75,301,284,329}
          : titleDevice>=0 ? lv_area_t{72,272,287,327} : lv_area_t{72,293,287,327};
      lv_obj_invalidate_area(image,&titleArea);
    }else{
      lcd_queue_full_refresh(true);
      lv_obj_invalidate(image);
    }
  }else {lcd_queue_full_refresh(false);lv_obj_invalidate_area(image,&changed);}
  lastPaintArea=paintArea;
  updateTitles();
  frames++;renderUs=(uint32_t)(esp_timer_get_time()-start);dirty=false;
  if(opening>=0){openingFrames++;openingPeakUs=max(openingPeakUs,renderUs); }
  if(perfRunning&&perfCount<OverviewPerfCapacity){
    // An invalidation superseded before flush stays in the trace with no publish.
    overviewPerfFrames[perfCount]={(uint32_t)start,renderUs,perfCacheUs,perfMisses,0,0,0,0,(uint32_t)(titleGroup+1),
                                   manualRunning?manualMotionAt:(uint32_t)visibleCount};
    overviewPerfCurrent=perfCount++;
  }
}
}
void honeycombBegin(lv_obj_t *screen,void (*open)(int,const char *),void (*back)()){
  for(int y=0;y<360;y++){int half=(int)sqrtf(180*180-(y-180)*(y-180));circleLeft[y]=180-half;circleRight[y]=180+half;if(circleRight[y]>359)circleRight[y]=359;}
  // A true-color image on the active screen covers the screen behind it.
  // Keep the top layer for the fade so LVGL can skip the background during pan.
  overviewScreen=screen;
  onOpen=open;onBack=back;root=lv_obj_create(screen);lv_obj_remove_style_all(root);lv_obj_set_size(root,360,360);lv_obj_set_style_bg_opa(root,LV_OPA_TRANSP,0);lv_obj_clear_flag(root,LV_OBJ_FLAG_SCROLLABLE);lv_obj_add_event_cb(root,touch,LV_EVENT_ALL,nullptr);
  groups=static_cast<Group *>(heap_caps_calloc(GroupCapacity,sizeof(Group),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  nodes=static_cast<Node *>(heap_caps_calloc(Capacity,sizeof(Node),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  bubbles=static_cast<Honeycomb::Bubble *>(heap_caps_calloc(Capacity,sizeof(Honeycomb::Bubble),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
  frame=(lv_color_t *)heap_caps_malloc(360*360*sizeof(lv_color_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);sprites=(lv_color_t *)heap_caps_malloc(Capacity*SpriteSize*SpriteSize*sizeof(lv_color_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);allocationOk=frame&&sprites&&groups&&nodes&&bubbles;
  nativeLeft=(uint8_t *)heap_caps_malloc(2*Capacity*SpriteSize,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(nativeLeft)nativeRight=nativeLeft+Capacity*SpriteSize;
  scaledPixels=(lv_color_t *)heap_caps_malloc(CachePixels*sizeof(lv_color_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);scaledLeft=(uint8_t *)heap_caps_malloc(CacheSlots*SpriteSize,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);scaledRight=(uint8_t *)heap_caps_malloc(CacheSlots*SpriteSize,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!scaledPixels||!scaledLeft||!scaledRight){heap_caps_free(scaledPixels);heap_caps_free(scaledLeft);heap_caps_free(scaledRight);scaledPixels=nullptr;scaledLeft=scaledRight=nullptr;}
  image=lv_img_create(root);lv_obj_clear_flag(image,LV_OBJ_FLAG_CLICKABLE);frameDesc.header.cf=LV_IMG_CF_TRUE_COLOR;frameDesc.header.w=360;frameDesc.header.h=360;frameDesc.data_size=360*360*sizeof(lv_color_t);frameDesc.data=(uint8_t *)frame;if(allocationOk){memset(frame,0,frameDesc.data_size);lv_img_set_src(image,&frameDesc);}
  lv_obj_add_event_cb(image,[](lv_event_t *event){
    auto *info=static_cast<lv_cover_check_info_t *>(lv_event_get_param(event));
    if(allocationOk&&imageOpacity==LV_OPA_COVER&&info->res!=LV_COVER_RES_MASKED)
      lv_event_set_cover_res(event,LV_COVER_RES_COVER);
  },LV_EVENT_COVER_CHECK,nullptr);
  if(allocationOk){
    arcCanvas=lv_canvas_create(root);
    lv_obj_add_flag(arcCanvas,LV_OBJ_FLAG_HIDDEN);
    lv_canvas_set_buffer(arcCanvas,frame,360,360,LV_IMG_CF_TRUE_COLOR);
  }
  titlePanel=lv_obj_create(root);
  lv_obj_remove_style_all(titlePanel);
  lv_obj_set_style_radius(titlePanel,16,0);
  lv_obj_set_style_bg_color(titlePanel,lv_color_hex(0x101014),0);
  lv_obj_set_style_bg_opa(titlePanel,LV_OPA_90,0);
  lv_obj_clear_flag(titlePanel,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);
  groupTitle=lv_label_create(titlePanel);
  closeRoomTitle=lv_label_create(titlePanel);
  for(auto *label : {groupTitle,closeRoomTitle}){
    lv_obj_remove_style_all(label);
    lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_CENTER,0);
    lv_label_set_long_mode(label,LV_LABEL_LONG_DOT);
    lv_obj_clear_flag(label,LV_OBJ_FLAG_CLICKABLE);
  }
  lv_obj_set_pos(closeRoomTitle,8,3);
  lv_obj_set_style_text_color(closeRoomTitle,lv_color_hex(0xB4B4C0),0);
  lv_obj_set_style_text_color(groupTitle,lv_color_hex(0xF4F4F5),0);
  lv_obj_add_flag(titlePanel,LV_OBJ_FLAG_HIDDEN);
  caption=lv_label_create(root);lv_obj_set_style_text_font(caption,&media_font_18,0);lv_obj_set_style_text_color(caption,lv_color_white(),0);lv_obj_set_style_bg_color(caption,lv_color_black(),0);lv_obj_set_style_bg_opa(caption,LV_OPA_80,0);lv_obj_set_style_text_align(caption,LV_TEXT_ALIGN_CENTER,0);lv_label_set_long_mode(caption,LV_LABEL_LONG_DOT);lv_obj_set_size(caption,210,27);lv_obj_set_pos(caption,75,301);lv_obj_clear_flag(caption,LV_OBJ_FLAG_CLICKABLE);lv_obj_add_flag(caption,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(root,LV_OBJ_FLAG_HIDDEN);
  if(allocationOk)rebuild();
}
static void refreshColors()
{
  if (!colorsDirty) return;
  colorsDirty = false;
  for (int i = 0; i < count; ++i) {
    auto &node = nodes[i];
    const auto color = widgetOverviewColor(node.profileIndex);
    if (node.color != color || node.art != widgetCardGlyph(*widgetOverviewCard(node.profileIndex))) {
      node.color = color;
      makeSprite(i);
      dirty = true;
    }
  }
}
void honeycombStatesChanged() { colorsDirty = true; }
bool honeycombShow(){if(!allocationOk)return false;if(generation!=widgetOverviewGeneration()||!count)rebuild();shown=true;contact=dragged=false;pressed=pressedGroup=opening=-1;vx=vy=0;lastStep=millis();showAt=lastStep-180;zoom=targetZoom;refreshColors();dirty=true;imageOpacity=LV_OPA_COVER;lv_obj_set_style_img_opa(image,imageOpacity,0);lastPaintArea={0,0,359,359};lv_obj_add_flag(caption,LV_OBJ_FLAG_HIDDEN);draw();lv_obj_clear_flag(root,LV_OBJ_FLAG_HIDDEN);lv_obj_move_foreground(root);return true;}
void honeycombHide(){
  finishManualTrace();
  shown=false;contact=false;pressed=opening=-1;
  lcd_queue_full_refresh(false);
  lv_obj_add_flag(root,LV_OBJ_FLAG_HIDDEN);
  if(lv_obj_get_parent(root)!=overviewScreen)lv_obj_set_parent(root,overviewScreen);
}
bool honeycombAnimating(){return shown&&millis()-lastDraw<40&&!powerDisplaySleeping();}
bool honeycombActive(){return shown;}
bool honeycombArmTouchTrace(){return armManualTrace();}
void honeycombLoop(int delta){
  if(!shown)return;if(generation!=widgetOverviewGeneration()){rebuild();imageOpacity=LV_OPA_COVER;lv_obj_set_style_img_opa(image,imageOpacity,0);lastPaintArea={0,0,359,359};}uint32_t now=millis();float dt=fminf(.1f,(now-lastStep)/1000.f);lastStep=now;
  refreshColors();
  if(delta&&opening<0){focusedGroup=-1;focusActive=false;targetZoom=Honeycomb::clamp(targetZoom*expf(Honeycomb::clamp(delta,-40,40)*.075f),.12f,2.f);if(contact)dragged=true;dirty=true;}
  if(manualRunning&&perfCount==OverviewPerfCapacity)finishManualTrace();
  if(perfRunning&&!manualRunning){
    uint32_t age=now-perfStart;
    if(age>=4000){
      perfRunning=false;perfFinished=now;release(180,180);
    }else{
      float angle=age*(6.2831853f/1000.f);
      if(perfCrossing){
        const auto &from=groups[crossFrom].center,&to=groups[crossTo].center;
        const float t=.5f-.5f*cosf(angle);
        panX=-(from.x+(to.x-from.x)*t);
        panY=-(from.y+(to.y-from.y)*t);
        dirty=true;
      }else move(180+75*sinf(angle),180+45*(1-cosf(angle)));
    }
  }
  float oldX=panX,oldY=panY,oldZoom=zoom,oldPress=pressProgress;
  zoom+=(targetZoom-zoom)*(1-expf(-dt*14));if(fabsf(zoom-targetZoom)<.001f)zoom=targetZoom;
  if(focusActive&&!contact){panX+=(focusX-panX)*(1-expf(-dt*12));panY+=(focusY-panY)*(1-expf(-dt*12));vx=vy=0;if(fabsf(panX-focusX)+fabsf(panY-focusY)<.1f)focusActive=false;}
  pressProgress+=((contact&&pressed>=0&&!dragged?1.f:0.f)-pressProgress)*(1-expf(-dt*24));
  const float lens=Honeycomb::groupLens(zoom), blend=1-expf(-dt*19);
  for(int g=0;g<groupCount;g++){
    const float target=g==titleGroup?1.f:0.f;
    const float before=groupEmphasis[g];
    groupEmphasis[g]+= (target-before)*blend;
    if(fabsf(target-groupEmphasis[g])<.006f)groupEmphasis[g]=target;
    if(lens>0&&fabsf(groupEmphasis[g]-before)>.0001f)dirty=true;
  }
  if(!contact&&opening<0&&!focusActive){float loX=-maxX,hiX=-minX,loY=-maxY,hiY=-minY;for(float left=dt;left>0;){float step=fminf(.016f,left);Honeycomb::springStep(panX,vx,loX,hiX,step);Honeycomb::springStep(panY,vy,loY,hiY,step);left-=step;}}
  if(fabsf(oldX-panX)+fabsf(oldY-panY)+fabsf(oldZoom-zoom)+fabsf(oldPress-pressProgress)>.002f)dirty=true;
  if(lastDrawInMotion && !(contact&&dragged) && fabsf(vx)+fabsf(vy)<=2.f &&
      fabsf(panX-lastPaintPanX)+fabsf(panY-lastPaintPanY)<=.1f && zoom==targetZoom)dirty=true;
  if(now-showAt<220||opening>=0)dirty=true;
  if(opening>=0&&now-openingAt>=200){
    const auto &destination=nodes[opening];
    if(onOpen)onOpen(destination.meter,destination.id);
    honeycombHide();return;
  }
  if(dirty&&!powerDisplaySleeping()&&now-lastDraw>=16)draw();
}
bool honeycombReceive(cJSON *m){
  auto *type=cJSON_GetObjectItemCaseSensitive(m,"type");if(!cJSON_IsString(type)||strcmp(type->valuestring,"overview"))return false;
  auto *action=cJSON_GetObjectItemCaseSensitive(m,"action");if(!cJSON_IsString(action))return true;
  auto number=[&](const char *key,float fallback){auto *v=cJSON_GetObjectItemCaseSensitive(m,key);return cJSON_IsNumber(v)&&isfinite(v->valuedouble)?(float)v->valuedouble:fallback;};
  if(!strcmp(action->valuestring,"zoom")){int delta=Honeycomb::clamp(number("delta",0),-40,40);honeycombLoop(delta);}
  else if(!strcmp(action->valuestring,"perfClear")&&!perfRunning&&millis()-perfFinished>=250)perfCount=0;
  else if((!strcmp(action->valuestring,"perfCold")||!strcmp(action->valuestring,"perfWarm")||!strcmp(action->valuestring,"crossCold")||!strcmp(action->valuestring,"crossWarm"))&&shown&&!perfRunning&&opening<0&&
      (!perfCount||millis()-perfFinished>=250)){
    perfCrossing=!strncmp(action->valuestring,"cross",5);
    if(perfCrossing){
      if(groupCount<2)return true;
      float best=1e20f;
      for(int a=0;a<groupCount;a++)for(int b=a+1;b<groupCount;b++){
        const float distance=hypotf(groups[a].center.x-groups[b].center.x,groups[a].center.y-groups[b].center.y);
        const float score=distance-(min(groups[a].members,groups[b].members)*1000.f);
        if(score<best){best=score;crossFrom=a;crossTo=b;}
      }
    }
    if(strstr(action->valuestring,"Cold"))for(auto &slot:scaled)slot.node=-1;
    panX=panY=vx=vy=0;
    zoom=targetZoom=Honeycomb::clamp(number("scale",perfCrossing?1.35f:2.f),.12f,2.f);
    contact=focusActive=false;
    titleGroup=titleDevice=pressedGroup=pressed=-1;
    memset(groupEmphasis,0,sizeof(groupEmphasis));
    press(180,180);dragged=true;
    if(perfCrossing){pressedGroup=-1;groupEmphasis[crossFrom]=1;titleGroup=crossFrom;}
    perfCount=0;overviewPerfCurrent=-1;perfFinished=0;perfStart=millis();perfRunning=true;
  }
  else if(!strcmp(action->valuestring,"reset")&&shown){panX=panY=vx=vy=0;zoom=targetZoom=fitZoom;contact=focusActive=false;focusedGroup=pressedGroup=pressed=opening=-1;dirty=true;}
  else if(!strcmp(action->valuestring,"repaint")&&shown)dirty=true;
  else if(!strcmp(action->valuestring,"focus")&&shown){auto *id=cJSON_GetObjectItemCaseSensitive(m,"group");if(cJSON_IsString(id))for(int g=0;g<groupCount;g++)if(!strcmp(groups[g].id,id->valuestring))focusGroup(g);}
  else if(!strcmp(action->valuestring,"press")&&shown)press(Honeycomb::clamp(number("x",180),0,359),Honeycomb::clamp(number("y",180),0,359));
  else if(!strcmp(action->valuestring,"move")&&shown)move(Honeycomb::clamp(number("x",180),0,359),Honeycomb::clamp(number("y",180),0,359));
  else if(!strcmp(action->valuestring,"release")&&shown)release(Honeycomb::clamp(number("x",180),0,359),Honeycomb::clamp(number("y",180),0,359));
  return true;
}
void honeycombTracePage(cJSON *trace,int offset){
  if(perfRunning||millis()-perfFinished<250||offset<0||offset>=perfCount)return;
  for(int i=offset;i<perfCount&&i<offset+16;i++){
    const auto &f=overviewPerfFrames[i];
    uint32_t done=__atomic_load_n(&f.completeUs,__ATOMIC_ACQUIRE);
    auto *sample=cJSON_CreateArray();
    const uint32_t fields[]={f.renderStart,f.renderUs,f.cacheUs,f.misses,f.composeUs,f.waitUs,done?f.publishUs:0,done,f.group,f.inputUs};
    for(auto value:fields)cJSON_AddItemToArray(sample,cJSON_CreateNumber(value));
    cJSON_AddItemToArray(trace,sample);
  }
}
void honeycombDiagnostics(cJSON *r){
  cJSON_AddBoolToObject(r,"overviewPerfRunning",perfRunning);
  cJSON_AddBoolToObject(r,"manualTouchArmed",manualArmed);
  cJSON_AddNumberToObject(r,"overviewPerfCount",!perfRunning&&millis()-perfFinished>=250?perfCount:0);
  cJSON_AddNumberToObject(r,"openingArcFrames",openingArcFrames);cJSON_AddNumberToObject(r,"openingFrames",openingFrames);cJSON_AddNumberToObject(r,"openingPeakUs",openingPeakUs);
  cJSON_AddBoolToObject(r,"overviewOpen",shown);cJSON_AddBoolToObject(r,"overviewMemoryOk",allocationOk);cJSON_AddNumberToObject(r,"overviewCount",count);cJSON_AddNumberToObject(r,"overviewVisible",visibleCount);cJSON_AddNumberToObject(r,"overviewZoom",zoom);cJSON_AddNumberToObject(r,"overviewTargetZoom",targetZoom);cJSON_AddNumberToObject(r,"overviewPanX",panX);cJSON_AddNumberToObject(r,"overviewPanY",panY);cJSON_AddNumberToObject(r,"overviewFrames",frames);cJSON_AddNumberToObject(r,"overviewRenderUs",renderUs);cJSON_AddNumberToObject(r,"overviewSpriteBytes",Capacity*SpriteSize*SpriteSize*sizeof(lv_color_t));
  cJSON_AddNumberToObject(r,"overviewGroupCount",groupCount);cJSON_AddNumberToObject(r,"overviewFitZoom",fitZoom);cJSON_AddBoolToObject(r,"overviewScaleCacheReady",scaledPixels!=nullptr);cJSON_AddNumberToObject(r,"overviewScaleCacheBytes",scaledPixels?CachePixels*sizeof(lv_color_t)+CacheSlots*SpriteSize*2:0);cJSON_AddNumberToObject(r,"overviewCacheHits",cacheHits);cJSON_AddNumberToObject(r,"overviewCacheMisses",cacheMisses);cJSON_AddNumberToObject(r,"overviewCacheBuildUs",cacheBuildUs);
  cJSON_AddStringToObject(r,"overviewFocusedDevice",shown&&titleDevice>=0&&opening<0&&(pressed<0||dragged)?nodes[titleDevice].id:"");
  cJSON_AddNumberToObject(r,"overviewFocusedGroup",titleGroup);
  if(shown && !lv_obj_has_flag(titlePanel,LV_OBJ_FLAG_HIDDEN)){
    cJSON_AddNumberToObject(r,"overviewTextSize",widgetOverviewTextSize());
    cJSON_AddBoolToObject(r,"overviewShowsRoomAndDevice",!lv_obj_has_flag(closeRoomTitle,LV_OBJ_FLAG_HIDDEN));
    cJSON_AddStringToObject(r,"overviewTitle",lv_label_get_text(groupTitle));
    if(!lv_obj_has_flag(closeRoomTitle,LV_OBJ_FLAG_HIDDEN))
      cJSON_AddStringToObject(r,"overviewRoomTitle",lv_label_get_text(closeRoomTitle));
  }
  if(shown){project();auto *items=cJSON_AddArrayToObject(r,"overviewItems");for(int i=0;i<count;i++){auto *n=cJSON_CreateObject();cJSON_AddStringToObject(n,"id",nodes[i].id);cJSON_AddStringToObject(n,"glyph",nodes[i].art?nodes[i].art->id:"");cJSON_AddNumberToObject(n,"x",bubbles[i].x);cJSON_AddNumberToObject(n,"y",bubbles[i].y);cJSON_AddNumberToObject(n,"size",bubbles[i].size);cJSON_AddNumberToObject(n,"color",nodes[i].color);cJSON_AddNumberToObject(n,"group",nodes[i].group);cJSON_AddItemToArray(items,n);}
    auto *islands=cJSON_AddArrayToObject(r,"overviewGroups");for(int g=0;g<groupCount;g++){auto *n=cJSON_CreateObject();cJSON_AddStringToObject(n,"id",groups[g].id);cJSON_AddNumberToObject(n,"x",(groups[g].titleArea.x1+groups[g].titleArea.x2)*.5);cJSON_AddNumberToObject(n,"y",(groups[g].titleArea.y1+groups[g].titleArea.y2)*.5);cJSON_AddBoolToObject(n,"visible",groups[g].titleVisible);cJSON_AddNumberToObject(n,"members",groups[g].members);cJSON_AddItemToArray(islands,n);}}
}
