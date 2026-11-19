#include "electric_demo.h"
#include "honeycomb.h"
#include "widget_bsp.h"
#include "power_bsp.h"
#include <string.h>

// Compatibility entry points retained for the main loop. The meter experiment
// lives separately under experiments/electric-meter/firmware-widget.
static lv_obj_t *deviceScreen,*overviewScreen;
static void back(){lv_scr_load(deviceScreen);powerHaptic(HapticCue::Swipe);}
static void openDevice(int,const char *id){if(widgetOverviewOpen(id))lv_scr_load(deviceScreen);}
void electricDemoBegin(){
  deviceScreen=lv_scr_act();overviewScreen=lv_obj_create(nullptr);lv_obj_remove_style_all(overviewScreen);
  lv_obj_set_size(overviewScreen,360,360);lv_obj_set_style_bg_color(overviewScreen,lv_color_black(),0);lv_obj_set_style_bg_opa(overviewScreen,LV_OPA_COVER,0);lv_obj_clear_flag(overviewScreen,LV_OBJ_FLAG_SCROLLABLE);
  honeycombBegin(overviewScreen,openDevice,back);
}
bool electricDemoActive(){return honeycombActive();}
void electricDemoOpenOverview(){if(!overviewScreen||honeycombActive())return;if(honeycombShow())lv_scr_load(overviewScreen);}
void electricDemoLoop(int delta){if(honeycombActive())honeycombLoop(delta);}
bool electricDemoReceive(cJSON *message){
  auto *type=cJSON_GetObjectItemCaseSensitive(message,"type");if(!cJSON_IsString(type))return false;
  if(!strcmp(type->valuestring,"electric_demo"))return true;
  if(strcmp(type->valuestring,"overview"))return false;
  auto *action=cJSON_GetObjectItemCaseSensitive(message,"action");if(!cJSON_IsString(action))return true;
  if(!strcmp(action->valuestring,"open")){electricDemoOpenOverview();return true;}
  if(!strcmp(action->valuestring,"close")){if(honeycombActive()){honeycombHide();back();}return true;}
  return honeycombReceive(message);
}
void electricDemoDiagnostics(cJSON *root){honeycombDiagnostics(root);cJSON_AddStringToObject(root,"activeView",honeycombActive()?"overview":"device");cJSON_AddStringToObject(root,"screenMode","device-islands");cJSON_AddBoolToObject(root,"meterExperimentEnabled",false);}
