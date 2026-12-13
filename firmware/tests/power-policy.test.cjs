const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const source = fs.readFileSync(path.join(__dirname, '../MediaKnob/power_policy.h'), 'utf8');
function compile(name,args) {
  const start=source.indexOf('{',source.indexOf(` ${name}(`)); let depth=1,end=start+1;
  for(;depth;end++){if(source[end]==='{')depth++;if(source[end]==='}')depth--;}
  const body=source.slice(start+1,end-1).replace(/\(uint32_t\)\(now - (p\.\w+)\)/g,'((now - $1) >>> 0)').replace(/\(uint32_t\)/g,'');
  return new Function(...args,body.replace('const unsigned seconds', 'const seconds'));
}
const valid=compile('powerTimeoutAllowed',['seconds']);
const idleRaw=compile('powerIdleDue',['p','now','inhibited','externalPower']);
const idle=(...args)=>!!idleRaw(...args);
const touch=compile('powerPolicyTouch',['p','pressed','now']);
const knob=compile('powerPolicyKnob',['p','now']);
const fresh=()=>({lastInput:100,lastKnob:0,sleepSeconds:60,sleeping:false,touchActive:false,swallowTouch:false,swallowKnob:false});
for(const seconds of [0,15,30,60,120,300])assert.equal(valid(seconds),true);
for(const seconds of [-1,1,14,16,600])assert.equal(valid(seconds),false);
let p=fresh();assert.equal(idle(p,60099,false),false);assert.equal(idle(p,60100,false),true);
assert.equal(idle(p,60100,true),false,'AP/OTA inhibits sleep');
p.sleepSeconds=0;assert.equal(idle(p,999999,false),false,'disabled sleep');
assert.equal(idle(p,30099,false,true),false);
assert.equal(idle(p,30100,false,true),true,'USB display blanks after 30 seconds even when battery timeout is disabled');
assert.equal(idle(p,30100,true,true),false,'OTA keeps USB display awake');
p=fresh();touch(p,true,60090);assert.equal(idle(p,999999,false),false,'held contact cannot sleep');
p=fresh();p.sleeping=true;assert.equal(touch(p,true,60100),false,'first touch only wakes');
assert.equal(p.sleeping,false);assert.equal(touch(p,true,60500),false,'entire held contact consumed');
assert.equal(knob(p,60501),false,'knob while wake contact also consumed');
assert.equal(touch(p,false,60600),false,'wake release cannot click');
assert.equal(knob(p,60650),false,'wake-contact ring burst stays consumed after contact release');
assert.equal(touch(p,true,60900),true,'next contact works');
p=fresh();p.sleeping=true;assert.equal(knob(p,60100),false);assert.equal(knob(p,60150),false);
assert.equal(knob(p,60300),false,'ongoing burst consumed');assert.equal(knob(p,60500),true,'new burst after quiet gap works');
p=fresh();p.lastInput=0xfffffff0;p.sleepSeconds=15;assert.equal(idle(p,20,false),false);assert.equal(idle(p,16000,false),true,'timer wrap');
p=fresh();p.sleeping=true;knob(p,0xfffffff0);assert.equal(knob(p,20),false);assert.equal(knob(p,300),true,'burst timer wrap');
const lcd=fs.readFileSync(path.join(__dirname,'../MediaKnob/lcd_bsp.c'),'utf8');
assert.match(lcd,/if \(powerDisplaySleeping\(\)\) \{\s*frame_flushes = 0;\s*overview_base = NULL;\s*full_refresh_requested = false;\s*lv_disp_flush_ready\(drv\);\s*return;\s*\}/,'sleep discards staged frame and releases LVGL without DMA');
assert.match(lcd,/getTouch\(&tp_x,&tp_y\);\s*if \(!powerTouchInput/,'touch polling runs before wake filter even asleep');
const main=fs.readFileSync(path.join(__dirname,'../MediaKnob/MediaKnob.ino'),'utf8');
assert.match(main,/displaySettings\.putUChar\("brightness", displayBrightness\);\s*}\s*powerSetBrightness\(displayBrightness\);/,'same-value brightness must still wake');
const implementation=fs.readFileSync(path.join(__dirname,'../MediaKnob/power_bsp.cpp'),'utf8');
assert.match(implementation,/powerIdleDue\(input, millis\(\), keepAwake, externalPower\)/);
assert.match(implementation,/WiFi\.setSleep\(sleeping && batteryPresent\)/,'Wi-Fi power saving is restricted to battery standby');
const deepCondition = implementation.match(/if \((!inhibited && input\.sleeping[\s\S]*?)\)\s*enterBatterySleep\(\);/)[1]
  .replaceAll('300000U', '300000').replace(/now - (batterySince|input.lastInput)/g, '((now - $1) >>> 0)');
const deepDue = new Function('inhibited', 'input', 'batteryPresent', 'now', 'batterySince', 'return ' + deepCondition);
const asleep = {sleeping: true, touchActive: false, lastInput: 0};
assert.equal(deepDue(false, asleep, true, 299999, 0), false);
assert.equal(deepDue(false, asleep, true, 300000, 0), true);
assert.equal(deepDue(false, asleep, false, 600000, 0), false, 'USB or unknown voltage inhibits deep sleep');
assert.equal(deepDue(false, asleep, true, 600000, 599999), false, 'freshly unplugged panel waits five minutes');
assert.equal(deepDue(true, asleep, true, 600000, 0), false, 'provisioning and OTA inhibit deep sleep');
assert.equal(deepDue(false, {...asleep, touchActive: true}, true, 600000, 0), false);
assert.equal(deepDue(false, {...asleep, lastInput: 0xfffffff0}, true, 299984, 0xfffffff0), true, 'timer wrap');
const supplyDecision = implementation.slice(implementation.indexOf('  const int cellRef'), implementation.indexOf('  const bool onCell'))
  .replace(/const (?:int|bool) /g, 'const ').replace('usb_serial_jtag_is_connected()', 'hasHost');
const detectSupply = new Function('env', 'batteryMv', 'hasHost', 'with(env){' + supplyDecision + 'return externalPower = usb;}');
const supply = {supplyCalibration: (3570 << 16) | 4120, supplyDisagreements: 0, externalPower: false};
assert.equal(detectSupply(supply, 4120, false), false);
assert.equal(detectSupply(supply, 4100, false), true, 'power-only cable after two settled samples');
assert.equal(detectSupply(supply, 3550, false), true, 'a single low sample does not switch sources');
assert.equal(detectSupply(supply, 4000, false), true);
assert.equal(detectSupply(supply, 3550, false), true);
assert.equal(detectSupply(supply, 3550, false), false, 'unplugged battery after two low samples');
assert.equal(detectSupply(supply, 3550, true), true, 'an enumerating host works even below the voltage threshold');
assert.match(implementation,/input\.sleepSeconds = 30/,'default sleep is30s');
assert.doesNotMatch(implementation,/Wire\.begin|i2c_driver_install|i2c_new_master_bus/);
assert.match(implementation,/i2c_master_write_read_device\(I2C_NUM_0, 0x5a/);
assert.match(implementation,/hapticLraLibrary = 6/,'interface effects use the LRA library');
assert.match(implementation,/cue == HapticCue::Ring \|\| lastCue == HapticCue::Ring\) \? 80 : 60/,'fast ring input leaves a longer gap between short effects');
assert.match(implementation,/if \(go & 1\) return;\s*if \(!playHaptic/,'rapid input does not restart an active effect');
assert.match(main,/combined != 0 && widgetRotationEnabled\(\)\) powerHaptic\(HapticCue::Ring\)/,'ring input selects the short ring cue');
assert.match(main,/if \(widgetSwipe\(direction\)\) \{ powerHaptic\(HapticCue::Swipe\)/,'card swipes select their own cue');
const effectBody=implementation.match(/void powerHaptic\(HapticCue cue\)\s*\{([\s\S]*?)\n\}/)[1]
  .replace(/const uint32_t/g,'const')
  .replace(/\(uint32_t\)\(millis\(\) - effectAt\)/g,'((millis() - effectAt) >>> 0)')
  .replace(/uint8_t go;/g,'let go;')
  .replace(/readReg\(hapticGoReg,go\)/g,'((go = readGo()) !== null)')
  .replace(/HapticCue::/g,'HapticCue.')
  .replace(/static_cast<uint8_t>\(cue\)/g,'cue');
const interfaceEffect=new Function('env','cue','with(env) {'+effectBody+'}');
const effectState={ready:true,bootDisplayRevealed:true,enabled:true,available:true,changed:false,
  effectPlayed:false,effectAt:0,effectCount:0,lastCue:1,now:100,driverBusy:false,
  HapticCue:{Ring:25},millis:()=>effectState.now,readGo:()=>Number(effectState.driverBusy),
  playHaptic:()=>true};
interfaceEffect(effectState,25);
assert.equal(effectState.effectCount,1);
for (let now=101;now<180;now++) { effectState.now=now; interfaceEffect(effectState,25); }
assert.equal(effectState.effectCount,1,'rapid detents leave at least 80 ms between effects');
effectState.now=180; effectState.driverBusy=true; interfaceEffect(effectState,25);
assert.equal(effectState.effectCount,1,'a busy driver is allowed to finish');
effectState.now=181; effectState.driverBusy=false; interfaceEffect(effectState,25);
assert.equal(effectState.effectCount,2);
assert.match(main,/Touch_Init\(\);[\s\S]*?powerBegin\(displayBrightness\);\s*lcd_lvgl_Init\(\);/,'start boot haptics after I2C and before display setup');
assert.match(implementation,/if \(!wokeFromInput && enabled && available\) \{[\s\S]*?xTaskCreate\(bootHapticsTask/,'physical wake skips boot vibration');
assert.match(implementation,/writeReg\(hapticFeedbackReg,feedbackRegister \| hapticSelectLra\)[\s\S]*?writeReg\(hapticControl3Reg,\(control3Register & ~hapticLraOpenLoop\) \| hapticRtpUnsigned\)/,'startup selects closed-loop LRA drive');
assert.match(implementation,/writeReg\(hapticModeReg,hapticRtpMode\) &&\s*writeReg\(hapticRtpReg,hapticFullScale\)/,'startup drives the RTP register in continuous playback mode');
assert.match(implementation,/readReg\(hapticLraPeriodReg,bootHapticResonancePeriod\)/,'capture measured actuator resonance while still driven');
assert.match(implementation,/const bool resetInput = writeReg\(hapticRtpReg,0\)[^;]+;\s*const bool restoredMode = writeReg\(hapticModeReg,0\)/,'boot stop silences RTP and restores normal effects');
assert.match(implementation,/vTaskDelayUntil\(&started,pdMS_TO_TICKS\(bootHapticLimitMs-bootHapticSampleMs\)\);\s*stopBootHaptics\(\);/,'boot haptics have an independent timeout');
assert.match(implementation,/if \(!lcd_reveal_boot_frame\(\)\) return;\s*stopBootHaptics\(\);[\s\S]*?setUpdutySubdivide\(duty\);/,'stop boot haptics before lighting the first frame');
console.log('Power policy source tests passed: allowed/disabled timeouts, AP/OTA inhibit, held contact, complete wake contact/burst consumption, cross-input wake protection, wrap; touch polling and SPI suppression; existing legacy I2C only.');
