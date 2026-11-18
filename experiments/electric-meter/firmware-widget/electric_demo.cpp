#include "electric_demo.h"
#include "lcd_bsp.h"
#include "power_bsp.h"
#include "touch_policy.h"
#include "honeycomb.h"
#include "widget_bsp.h"
#include <math.h>

LV_IMG_DECLARE(electric_backplate);
LV_IMG_DECLARE(cold_backplate);
LV_IMG_DECLARE(hot_backplate);
LV_FONT_DECLARE(electric_digits_27);
LV_FONT_DECLARE(media_font_18);
LV_FONT_DECLARE(meter_value_14);
static lv_obj_t *digits[8][2], *hands[2], *disk, *powerText, *powerWindow, *detailText[2];
static const int DigitCenters[]={72,101,129,158,187,220,249,278};
static lv_point_t handPoints[2][2];
static double targetKw=1.84, actualKw=1.84, energyKwh=1284.762, phase=0, lastLoad=1.84, volts=230;
struct MeterState {double target,actual,total,phase,last;};
static MeterState meters[3]={{1.84,1.84,1284.762,0,1.84},{6.2,6.2,128.347,0,6.2},{3.5,3.5,86.912,0,3.5}};
static const char *meterIds[]={"electricity","cold","hot"};
static int selectedMeter;
static lv_obj_t *background;
static lv_point_t touchOrigin;
static uint32_t touchAt;
static bool touchMoved,swipeHandled;
static uint32_t lastUpdate, frameCount;
static int lastDigit[8][2], lastY[8][2], lastDiskX=-999;
static char lastPowerText[16];
static char lastDetailText[2][16];
enum class View{Meter,Overview,Normal};
static View view=View::Meter,previousView=View::Meter;
static lv_obj_t *demoScreen,*normalScreen,*meterLayer;

static void setTarget(double value) { meters[selectedMeter].target=fmax(0,fmin(selectedMeter?20:8,value)); }
static void toggle() { auto &m=meters[selectedMeter];if(m.target>0){m.last=m.target;setTarget(0);}else setTarget(m.last);powerHaptic(); }
static void selectMeter(int index)
{
  selectedMeter=(index%3+3)%3;
  const lv_img_dsc_t *images[]={&electric_backplate,&cold_backplate,&hot_backplate};
  lv_img_set_src(background,images[selectedMeter]);
  const auto color=lv_color_hex(0xECE8E0);
  for(int i=0;i<2;i++)lv_obj_set_style_line_color(hands[i],color,0);
  for(int i=0;i<8;i++)for(int j=0;j<2;j++){lastDigit[i][j]=-1;lastY[i][j]=-999;}
  lastPowerText[0]=0;lastDetailText[0][0]=lastDetailText[1][0]=0;lastDiskX=-999;powerHaptic();
}
static void overviewBack(){view=previousView;if(view==View::Normal)lv_scr_load(normalScreen);else{lv_obj_clear_flag(meterLayer,LV_OBJ_FLAG_HIDDEN);lv_scr_load(demoScreen);}}
static void overviewOpen(int meter,const char *id){
  if(meter>=0){view=View::Meter;selectMeter(meter);lv_obj_clear_flag(meterLayer,LV_OBJ_FLAG_HIDDEN);lv_scr_load(demoScreen);}
  else if(widgetOverviewOpen(id)){view=View::Normal;lv_scr_load(normalScreen);}else overviewBack();
}
bool electricDemoActive(){return view!=View::Normal||honeycombActive();}
void electricDemoOpenOverview(){
  if(!demoScreen||honeycombActive())return;previousView=view;
  if(honeycombShow()){view=View::Overview;lv_obj_add_flag(meterLayer,LV_OBJ_FLAG_HIDDEN);lv_scr_load(demoScreen);powerHaptic();}
}
static void touch(lv_event_t *event)
{
  auto *input=lv_indev_get_act();if(!input)return;
  lv_point_t point;lv_indev_get_point(input,&point);auto code=lv_event_get_code(event);
  if(code==LV_EVENT_PRESSED){touchOrigin=point;touchAt=millis();touchMoved=false;swipeHandled=false;}
  else if(code==LV_EVENT_PRESSING||code==LV_EVENT_RELEASED){
    int dx=point.x-touchOrigin.x,dy=point.y-touchOrigin.y;
    if(TouchPolicy::moved(dx,dy))touchMoved=true;
    auto swipe=TouchPolicy::swipe(dx,dy);
    if(!swipeHandled&&swipe==TouchPolicy::Swipe::Down){swipeHandled=true;electricDemoOpenOverview();return;}
    if(!swipeHandled&&(swipe==TouchPolicy::Swipe::Left||swipe==TouchPolicy::Swipe::Right)){
      swipeHandled=true;selectMeter(selectedMeter+(swipe==TouchPolicy::Swipe::Left?1:-1));
    }
  }else if(code==LV_EVENT_SHORT_CLICKED&&!swipeHandled&&TouchPolicy::tap(touchMoved,millis()-touchAt))toggle();
}
static lv_obj_t *plain(lv_obj_t *parent,int x,int y,int w,int h)
{
  auto *object=lv_obj_create(parent);lv_obj_remove_style_all(object);lv_obj_set_pos(object,x,y);lv_obj_set_size(object,w,h);
  lv_obj_clear_flag(object,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);return object;
}
static void positionHand(int index,double angle)
{
  const int cx=index?225:134,cy=77;const double a=angle*M_PI/180;
  lv_point_t points[2]={{(lv_coord_t)lround(cx-sin(a)*5),(lv_coord_t)lround(cy+cos(a)*5)},
    {(lv_coord_t)lround(cx+sin(a)*25),(lv_coord_t)lround(cy-cos(a)*25)}};
  if(memcmp(points,handPoints[index],sizeof(points))!=0){memcpy(handPoints[index],points,sizeof(points));lv_line_set_points(hands[index],handPoints[index],2);lv_obj_invalidate(hands[index]);}
}
void electricDemoBegin()
{
  normalScreen=lv_scr_act();demoScreen=lv_obj_create(nullptr);lv_obj_remove_style_all(demoScreen);lv_obj_set_size(demoScreen,360,360);lv_obj_set_style_bg_color(demoScreen,lv_color_black(),0);lv_obj_set_style_bg_opa(demoScreen,LV_OPA_COVER,0);lv_obj_clear_flag(demoScreen,LV_OBJ_FLAG_SCROLLABLE);
  auto *screen=meterLayer=lv_obj_create(demoScreen);lv_obj_remove_style_all(screen);lv_obj_set_size(screen,360,360);
  lv_obj_set_style_bg_color(screen,lv_color_black(),0);lv_obj_set_style_bg_opa(screen,LV_OPA_COVER,0);
  lv_obj_clear_flag(screen,LV_OBJ_FLAG_SCROLLABLE);lv_obj_add_event_cb(screen,touch,LV_EVENT_ALL,nullptr);
  background=lv_img_create(screen);lv_img_set_src(background,&electric_backplate);lv_obj_clear_flag(background,LV_OBJ_FLAG_CLICKABLE);
  for(int i=0;i<2;i++){
    hands[i]=lv_line_create(screen);lv_obj_set_style_line_color(hands[i],lv_color_hex(0xECE8E0),0);lv_obj_set_style_line_width(hands[i],2,0);lv_obj_set_style_line_rounded(hands[i],true,0);
    auto *hub=plain(screen,(i?225:134)-3,74,6,6);lv_obj_set_style_radius(hub,LV_RADIUS_CIRCLE,0);lv_obj_set_style_bg_color(hub,lv_color_hex(0xECE8E0),0);lv_obj_set_style_bg_opa(hub,LV_OPA_COVER,0);
  }
  auto *window=plain(screen,56,119,236,41);
  for(int i=0;i<8;i++)for(int j=0;j<2;j++){
    auto *label=digits[i][j]=lv_label_create(window);lv_obj_set_style_text_font(label,&electric_digits_27,0);lv_obj_set_style_text_color(label,lv_color_hex(0xEDE9DB),0);
    lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_CENTER,0);lv_obj_set_width(label,28);lv_obj_set_x(label,DigitCenters[i]-56-14);lv_obj_clear_flag(label,LV_OBJ_FLAG_CLICKABLE);
    lastDigit[i][j]=-1;lastY[i][j]=-999;
  }
  powerWindow=plain(screen,123,184,114,13);
  powerText=lv_label_create(powerWindow);lv_obj_set_style_text_font(powerText,&meter_value_14,0);lv_obj_set_style_text_color(powerText,lv_color_hex(0xECE8E0),0);lv_obj_set_style_text_align(powerText,LV_TEXT_ALIGN_CENTER,0);lv_obj_set_width(powerText,114);
  for(int i=0;i<2;i++){detailText[i]=lv_label_create(screen);lv_obj_set_style_text_font(detailText[i],&lv_font_montserrat_14,0);lv_obj_set_style_text_color(detailText[i],lv_color_hex(0xECE8E0),0);lv_obj_set_style_text_align(detailText[i],LV_TEXT_ALIGN_CENTER,0);lv_obj_set_pos(detailText[i],i?215:90,209);lv_obj_set_width(detailText[i],75);}
  auto *diskWindow=plain(screen,89,264,180,16);disk=plain(diskWindow,0,0,5,16);lv_obj_set_style_bg_color(disk,lv_color_hex(0x272A25),0);lv_obj_set_style_bg_opa(disk,LV_OPA_COVER,0);
  honeycombBegin(demoScreen,overviewOpen,overviewBack);
  lastUpdate=millis();lv_scr_load(demoScreen);electricDemoLoop(0);
}
void electricDemoLoop(int delta)
{
  const bool overviewInput=honeycombActive();
  if(overviewInput)honeycombLoop(delta);
  if(delta&&!overviewInput&&view==View::Meter)setTarget(meters[selectedMeter].target+delta*(selectedMeter?.2:.1));
  uint32_t now=millis(),elapsed=now-lastUpdate;if(elapsed<25)return;lastUpdate=now;
  // No catch-up jump after screen sleep, OTA or a suspended debugger.
  const double dt=fmin(elapsed/1000.,.1);
  for(int i=0;i<3;i++){
    auto &m=meters[i];double old=m.actual;m.actual+=(m.target-m.actual)*(1-exp(-dt/.45));if(fabs(m.actual-m.target)<.0001)m.actual=m.target;
    double average=(old+m.actual)*.5;
    m.total+=average*dt/(i?60000.:3600.);m.phase=fmod(m.phase+average*dt/(i?60.:6.),1.);
  }
  auto &active=meters[selectedMeter];targetKw=active.target;actualKw=active.actual;energyKwh=active.total;phase=active.phase;
  volts=230+sin(now/8000.)*1.4;
  if(view!=View::Meter)return;
  positionHand(0,-135+270*(selectedMeter?actualKw/30:volts/400));
  positionHand(1,-135+270*(selectedMeter?(selectedMeter==1?12.:58.)/100:(actualKw*1000/volts)/40));
  for(int i=0;i<8;i++){
    const double value=energyKwh*1000/pow(10,7-i),fraction=value-floor(value),carry=i==7?fraction:fmax(0,(fraction-.9)*10);
    for(int j=0;j<2;j++){
      int digit=((int)floor(value)+j)%10,y=(41-electric_digits_27.line_height)/2+j*39-(int)lround(carry*39);
      if(lastDigit[i][j]!=digit){char text[2]={(char)('0'+digit),0};lv_label_set_text(digits[i][j],text);
        lv_font_glyph_dsc_t glyph;if(lv_font_get_glyph_dsc(&electric_digits_27,&glyph,text[0],0))lv_obj_set_x(digits[i][j],DigitCenters[i]-56-14+((int)glyph.adv_w-(int)glyph.box_w)/2-glyph.ofs_x);
        lastDigit[i][j]=digit;}
      if(lastY[i][j]!=y){lv_obj_set_y(digits[i][j],y);lastY[i][j]=y;}
    }
  }
  char text[16];snprintf(text,sizeof(text),"%.2f",actualKw);if(strcmp(text,lastPowerText)){strcpy(lastPowerText,text);lv_label_set_text(powerText,text);lv_obj_center(powerText);}
  for(int i=0;i<2;i++){double value=selectedMeter?(i?3.2:(selectedMeter==1?12.:58.)):(i?actualKw*1000/volts:volts);snprintf(text,sizeof(text),i?"%.2f":"%.0f",value);if(strcmp(text,lastDetailText[i])){strcpy(lastDetailText[i],text);lv_label_set_text(detailText[i],text);}}
  double angle=phase*2*M_PI;int x=(int)lround(88+sin(angle)*84);if(x!=lastDiskX){lv_obj_set_x(disk,x);lastDiskX=x;}
  lv_obj_set_style_bg_opa(disk,cos(angle)>0?(lv_opa_t)lround(sqrt(cos(angle))*255):0,0);frameCount++;
}
bool electricDemoReceive(cJSON *root)
{
  const auto *overviewType=cJSON_GetObjectItemCaseSensitive(root,"type");
  if(cJSON_IsString(overviewType)&&!strcmp(overviewType->valuestring,"overview")){
    const auto *action=cJSON_GetObjectItemCaseSensitive(root,"action");if(cJSON_IsString(action)&&!strcmp(action->valuestring,"open")){electricDemoOpenOverview();return true;}
    if(cJSON_IsString(action)&&!strcmp(action->valuestring,"close")){if(honeycombActive()){honeycombHide();overviewBack();}return true;}
    return honeycombReceive(root);
  }
  const auto *type=cJSON_GetObjectItemCaseSensitive(root,"type");if(!cJSON_IsString(type)||strcmp(type->valuestring,"electric_demo"))return false;
  const auto *selection=cJSON_GetObjectItemCaseSensitive(root,"select");if(cJSON_IsNumber(selection)&&selection->valuedouble==selection->valueint&&selection->valueint>=0&&selection->valueint<3){honeycombHide();overviewOpen(selection->valueint,"");}
  const auto *load=cJSON_GetObjectItemCaseSensitive(root,selectedMeter?"flow":"kw");if(cJSON_IsNumber(load)&&isfinite(load->valuedouble)&&load->valuedouble>=0&&load->valuedouble<=(selectedMeter?20:8))setTarget(load->valuedouble);return true;
}
void electricDemoDiagnostics(cJSON *root)
{
  honeycombDiagnostics(root);cJSON_AddStringToObject(root,"activeView",honeycombActive()?"overview":view==View::Meter?"meter":"device");
  cJSON_AddStringToObject(root,"screenMode","electric-meter-demo");cJSON_AddNumberToObject(root,"demoTargetKw",meters[0].target);cJSON_AddNumberToObject(root,"demoActualKw",meters[0].actual);cJSON_AddNumberToObject(root,"demoEnergyKwh",meters[0].total);cJSON_AddNumberToObject(root,"demoDiskPhase",meters[0].phase);cJSON_AddNumberToObject(root,"demoVoltage",volts);cJSON_AddNumberToObject(root,"demoCurrent",meters[0].actual*1000/volts);cJSON_AddNumberToObject(root,"demoFrames",frameCount);
  cJSON_AddStringToObject(root,"demoCard",meterIds[selectedMeter]);cJSON_AddNumberToObject(root,"demoCardCount",3);
  cJSON_AddStringToObject(root,"demoTheme","dark-instrument");
  cJSON_AddNumberToObject(root,"demoRegisterRestOffset",(41-electric_digits_27.line_height)/2);
  cJSON_AddNumberToObject(root,"demoValueFontHeight",meter_value_14.line_height);
  lv_area_t valueArea,windowArea;lv_obj_get_coords(powerText,&valueArea);lv_obj_get_coords(powerWindow,&windowArea);
  cJSON_AddBoolToObject(root,"demoValueFits",valueArea.x1>=windowArea.x1&&valueArea.x2<=windowArea.x2&&valueArea.y1>=windowArea.y1&&valueArea.y2<=windowArea.y2);
  cJSON *items=cJSON_AddArrayToObject(root,"demoMeters");for(int i=0;i<3;i++){auto *item=cJSON_CreateObject();cJSON_AddStringToObject(item,"id",meterIds[i]);cJSON_AddNumberToObject(item,"target",meters[i].target);cJSON_AddNumberToObject(item,"actual",meters[i].actual);cJSON_AddNumberToObject(item,"total",meters[i].total);cJSON_AddNumberToObject(item,"phase",meters[i].phase);cJSON_AddItemToArray(items,item);}
}
