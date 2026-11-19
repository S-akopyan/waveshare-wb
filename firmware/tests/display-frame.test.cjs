const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const folder = path.join(__dirname, '../MediaKnob');
function body(source, name) {
  const match = new RegExp(`\\b${name}\\([^;{}]*\\)\\s*\\{`).exec(source);
  assert.ok(match, `${name} exists`);
  let start = source.indexOf('{', match.index), end = start + 1, depth = 1;
  for (; depth; end++) { if(source[end] === '{') depth++; if(source[end] === '}') depth--; }
  return source.slice(start + 1, end - 1);
}
const headerPath = path.join(folder, 'lcd_frame.h');
assert.ok(fs.existsSync(headerPath), 'frame assembly helper exists');
const header = fs.readFileSync(headerPath, 'utf8');
const copy = new Function('frame', 'stride', 'x1', 'y1', 'x2', 'y2', 'pixels', body(header, 'lcdFrameCopy')
  .replace(/\b(?:int|size_t)\s+/g, 'let ').replace(/memcpy\(frame \+ ([^,]+), pixels \+ ([^,]+), ([^;]+)\);/, 'frame.set(pixels.slice($2, ($2) + width), $1);'));
const frame = new Uint16Array(36), a = Uint16Array.from([1,2,3,4]), b = Uint16Array.from([8,9,10,11,12,13]);
copy(frame, 6, 1, 1, 2, 2, a);
a.fill(99); // LVGL reuses this partial render buffer before the frame is published.
copy(frame, 6, 3, 0, 4, 2, b);
assert.deepEqual(Array.from(frame), [0,0,0,8,9,0, 0,1,2,10,11,0, 0,3,4,12,13,0, 0,0,0,0,0,0, 0,0,0,0,0,0, 0,0,0,0,0,0]);
const source = fs.readFileSync(path.join(folder, 'lcd_bsp.c'), 'utf8');
const flush = body(source, 'example_lvgl_flush_cb');
assert.ok(flush.indexOf('lcdFrameCopy') < flush.indexOf('lv_disp_flush_is_last'), 'copy even the last LVGL buffer before reusing DMA memory');
assert.ok(flush.indexOf('lv_disp_flush_is_last') < flush.indexOf('lcd_publish_frame'), 'only publish completed refresh');
const publish = body(source, 'lcd_publish_pixels');
assert.ok(publish.indexOf('xSemaphoreTake') < publish.indexOf('memcpy'), 'wait for previous DMA before overwriting bounce buffer');
assert.match(publish, /y = y1; y <= y2;/, 'publish in panel scan order after software 180 rotation');
const complete = body(source, 'example_notify_lvgl_flush_ready');
assert.doesNotMatch(complete, /lv_disp_flush_ready/, 'DMA callbacks cannot release LVGL while multiple stripe transfers remain');
assert.match(complete, /xSemaphoreGiveFromISR/);
assert.match(source, /MALLOC_CAP_SPIRAM/);
assert.match(source, /lastPublishUs/);
assert.match(source, /lastFrameUs/);
assert.doesNotMatch(source.split('void lcd_lvgl_Init')[0], /\{(?:0x29|LCD_CMD_DISPON),/i);
const reveal = new Function('env', 'with(env) {' + body(source, 'lcd_reveal_boot_frame')
  .replace(/\(uint32_t\)/g,'').replace(/\bNULL\b/g,'null') + '}');
let shouldPublish = false, shouldEnable = false, enableCount = 0, bootClock = 0;
const boot = {
  render_stats: { bootFrameReadyUs: 0, bootPanelOnUs: 0 },
  lcd_queue_full_refresh: enabled => assert.equal(enabled,false),
  lv_scr_act: () => ({}), lv_obj_invalidate() {},
  lv_refr_now() { if (shouldPublish) boot.render_stats.bootFrameReadyUs = ++bootClock; },
  lcd_set_display_sleep(sleeping) { assert.equal(sleeping,false); ++enableCount; return shouldEnable; },
  esp_timer_get_time: () => ++bootClock,
};
assert.equal(reveal(boot),false,'absent complete frame keeps the panel dark');
assert.equal(enableCount,0);
shouldPublish = true;
assert.equal(reveal(boot),false,'display-on failure leaves boot pending');
shouldEnable = true;
assert.equal(reveal(boot),true);
assert.ok(boot.render_stats.bootPanelOnUs > boot.render_stats.bootFrameReadyUs);
assert.equal(reveal(boot),true,'completed startup is idempotent');
assert.equal(enableCount,2);
const driver = fs.readFileSync(path.join(folder, 'esp_lcd_sh8601.c'), 'utf8');
assert.match(body(driver, 'panel_sh8601_draw_bitmap'), /return tx_color\(/, 'propagate DMA submission failure instead of hanging flush');
console.log('Display frame assembly passed: retained partial pixels, copied source ownership, completed-refresh gate, DMA bounce lifetime and native scan order.');

// Execute the production publish loop against an adversarial DMA boundary.
// Completion is deferred until the following wait; copies while DMA owns the
// bounce allocation throw, as does any source mutation before completion.
const publishCode = publish
  .replace(/\bconst (?:int|uint32_t)\s+/g, 'const ').replace(/\b(?:int|bool|esp_err_t)\s+/g, 'let ')
  .replace(/\(uint32_t\)/g, '')
  .replace(/memcpy\(lcd_dma_buffer \+ row \* width,\s*pixels \+ \(y \+ row\) \* EXAMPLE_LCD_H_RES \+ x1,\s*width \* sizeof\(lv_color_t\)\);/, 'copyBounce(row * width, (y + row) * EXAMPLE_LCD_H_RES + x1, width);');
const publishPixels = new Function('env', 'panel', 'pixels', 'x1', 'y1', 'x2', 'y2', 'with(env) {' + publishCode + '}');
const executePublish = (env, panel) => publishPixels(env, panel, env.lcd_frame, 1, 0, 4, 5);
let busy = false, token = true, pending, stall = false, submitError = false, clock = 0;
let transfers = [];
const env = {
 frame_x1: 1, frame_x2: 4, frame_y1: 0, frame_y2: 5,
 EXAMPLE_LVGL_BUF_HEIGHT: 2, EXAMPLE_LCD_H_RES: 6, LCD_DMA_TIMEOUT_MS: 100,
 lcd_dma_ready: {}, lcd_dma_buffer: new Uint16Array(12), lcd_frame: Uint16Array.from({length:36}, (_,i)=>i),
 pdTRUE: 1, ESP_OK: 0, render_stats: { dmaTransfers:0, framePublishCount:0, flushErrors:0, maxPublishUs:0 },
 esp_timer_get_time: () => ++clock, pdMS_TO_TICKS: n=>n,
 copyBounce(dst, src, width) { assert.equal(busy,false,'DMA source must be immutable until completion'); env.lcd_dma_buffer.set(env.lcd_frame.slice(src,src+width),dst); },
 xSemaphoreTake() {
  if(busy && !stall) { assert.deepEqual(Array.from(env.lcd_dma_buffer),pending,'source survives asynchronous transfer'); busy=false; token=true; }
  if(!token) return 0; token=false; return 1;
 },
 xSemaphoreGive() { assert.equal(busy,false); token=true; },
 esp_lcd_panel_draw_bitmap(panel,x1,y1,x2,y2,buffer) {
  if(submitError) return -1;
  assert.equal(busy,false); busy=true; pending=Array.from(buffer);
  transfers.push({x1,y1,x2,y2,pixels:Array.from(buffer.slice(0,(x2-x1)*(y2-y1)))}); return 0;
 }, ESP_LOGE() {}, esp_err_to_name: n=>String(n)
};
assert.equal(executePublish(env,{}),true);
assert.deepEqual(transfers.map(t=>[t.y1,t.y2]),[[0,2],[2,4],[4,6]]);
assert.deepEqual(transfers.flatMap(t=>t.pixels),[1,2,3,4,7,8,9,10,13,14,15,16,19,20,21,22,25,26,27,28,31,32,33,34]);
assert.equal(env.render_stats.framePublishCount,1);
stall=true;
assert.equal(executePublish(env,{}),false,'completion timeout returns control');
const owned=Array.from(env.lcd_dma_buffer), queued=transfers.length;
assert.equal(executePublish(env,{}),false,'next frame also respects outstanding DMA');
assert.deepEqual(Array.from(env.lcd_dma_buffer),owned);
assert.equal(transfers.length,queued,'timeout cannot submit or overwrite another stripe');
stall=false;
assert.equal(executePublish(env,{}),true,'late completion allows safe retry');
submitError=true;
assert.equal(executePublish(env,{}),false,'submission error returns control and releases token');
submitError=false;
assert.equal(executePublish(env,{}),true,'submission failure is recoverable');
assert.equal(env.render_stats.flushErrors,3);
console.log('Production DMA loop passed: deferred completion, stride packing, bounded timeout, no overwrite after timeout, late completion retry and submission failure.');

const flushCode = flush.replace(/\(uint16_t \*\)|\(const uint16_t \*\)|\(esp_lcd_panel_handle_t\)|\(uint32_t\)/g,'')
  .replace(/->/g,'.').replace(/\b(?:lv_color_t \*|OverviewPerfFrame \*|bool |uint32_t )/g,'let ')
  .replace(/&overviewPerfFrames\[/g,'overviewPerfFrames[').replace(/\bNULL\b/g,'null');
const executeFlush = new Function('env','drv','area','color_map','with(env) {'+flushCode+'}');
let ready=0, published=0, last=false, sleeping=false;
const assembly={ overview_base:null, frame_flushes:0, frame_started_us:0, frame_x1:0,frame_x2:0,frame_y1:0,frame_y2:0,
 lcd_frame:new Uint16Array(36),lcd_spare_frame:new Uint16Array(36),lcd_pending_frame:null,
 full_refresh_requested:false,async_refresh:false,async_started_us:0,async_flush_count:0,
 async_perf_index:-1,overviewPerfCurrent:-1,overviewPerfFrames:[{}],
 EXAMPLE_LCD_H_RES:6,EXAMPLE_LCD_V_RES:6,render_stats:{bootFrameReadyUs:0},esp_timer_get_time:()=>++clock,lcd_publisher:{},
 lcd_wait_for_publish() {
   if (this.lcd_pending_frame) {
     this.lcd_spare_frame=this.lcd_pending_frame; this.lcd_pending_frame=null;
   }
   return true;
 },
 xTaskNotifyGive() {},
 powerDisplaySleeping:()=>sleeping,lv_disp_flush_ready:()=>ready++,lcdFrameCopy:copy,lv_disp_flush_is_last:()=>last,
 lcd_publish_frame() { published++; assert.deepEqual(Array.from(assembly.lcd_frame.slice(7,9)),[1,2]); assert.deepEqual(Array.from(assembly.lcd_frame.slice(15,17)),[3,4]); return true; }
};
const first=Uint16Array.from([1,2]);
executeFlush(assembly,{user_data:{}},{x1:1,y1:1,x2:2,y2:1},first);
first.fill(99);
assert.equal(published,0);assert.equal(ready,1);
last=true;
executeFlush(assembly,{user_data:{}},{x1:3,y1:2,x2:4,y2:2},Uint16Array.from([3,4]));
assert.equal(published,1);assert.equal(ready,2);assert.equal(assembly.frame_flushes,0);
assert.deepEqual([assembly.frame_x1,assembly.frame_y1,assembly.frame_x2,assembly.frame_y2],[1,1,4,2]);
sleeping=true;
executeFlush(assembly,{user_data:{}},{x1:0,y1:0,x2:0,y2:0},Uint16Array.from([100]));
assert.equal(published,1);assert.equal(ready,3);assert.equal(assembly.lcd_frame[0],0);
console.log('Production LVGL flush passed: completed-frame gate, reused source buffers, dirty union, exactly one ready per part and sleep discard.');

sleeping=false;
assembly.full_refresh_requested=true;
assembly.overviewPerfCurrent=0;
const screen={x1:0,y1:0,x2:5,y2:5};
executeFlush(assembly,{user_data:{}},screen,new Uint16Array(36).fill(7));
assert.equal(assembly.async_perf_index,0);
assert.equal(assembly.overviewPerfCurrent,-1);
assert.ok(assembly.overviewPerfFrames[0].composeUs>=0 && assembly.overviewPerfFrames[0].waitUs>=0);
const firstPending=assembly.lcd_pending_frame;
assert.ok(firstPending.every(pixel=>pixel===7));
assert.notEqual(assembly.lcd_frame,firstPending);
assembly.full_refresh_requested=true;
executeFlush(assembly,{user_data:{}},screen,new Uint16Array(36).fill(9));
assert.ok(firstPending.every(pixel=>pixel===7),'staged pixels survive preparation of the next frame');
const secondPending=assembly.lcd_pending_frame;
assert.notEqual(secondPending,firstPending);
assembly.lcd_publish_frame=()=>true;
executeFlush(assembly,{user_data:{}},{x1:1,y1:1,x2:1,y2:1},Uint16Array.of(8));
assert.equal(assembly.lcd_frame,secondPending,'partial frame edits the last complete image');
assert.equal(assembly.lcd_frame[7],8);
assert.equal(assembly.lcd_frame[35],9);
console.log('Asynchronous full-frame staging preserves the DMA source and carries forward untouched pixels in a subsequent partial frame.');

const overviewPixels = Uint16Array.from({length:36}, (_, i) => i + 100);
assembly.overview_base = overviewPixels;
assembly.stage_overview_base = function() {
  this.lcd_frame.set(Array.from(this.overview_base).reverse());
  this.overview_base = null;
};
assembly.full_refresh_requested = true;
executeFlush(assembly, {}, {x1:1,y1:1,x2:2,y2:1}, Uint16Array.of(5,6));
const expectedOverview = Array.from(overviewPixels).reverse();
expectedOverview.splice(7,2,5,6);
assert.deepEqual(Array.from(assembly.lcd_pending_frame), expectedOverview,
  'a label-only flush publishes the entire rotated overview with the LVGL overlay');
