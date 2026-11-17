const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const read=name=>fs.readFileSync(path.join(__dirname,'../MediaKnob',name),'utf8');
const source=read('media_view.cpp'),header=read('media_view.h'),main=read('MediaKnob.ino'),icons=read('icon_bsp.cpp');
const layoutStart=header.indexOf('{ return');
const layoutBody=header.slice(layoutStart+1,header.indexOf('; }',layoutStart)+1).replace(/MediaIconLayout\{([^}]+)\}/g,(_,values)=>{const [x,y,size]=values.split(',');return `({x:${x},y:${y},size:${size}})`});
const layout=new Function('master',layoutBody);
assert.deepEqual(layout(false),{x:48,y:48,size:264});
const master=layout(true);assert.equal(master.x+master.size/2,180);assert.ok(master.size<=180);
assert.ok(master.y+master.size<238,'icon ends before track text');
assert.ok(264+24<298,'artist ends before media dock');
const start=source.indexOf('{',source.indexOf('static void frame('));const end=source.indexOf('\n}',start);
const frame=new Function('progress','animationDirection','oldCardImage','currentCardImage','lv_obj_set_x',source.slice(start+1,end));
for(const direction of [-1,1])for(let p=0;p<=255;p++){
 const positions={};frame(p,direction,'old','new',(key,x)=>positions[key]=Math.trunc(x)||0);
 assert.ok(Math.abs((positions.new-positions.old)-direction*360)<=1,'outgoing and incoming stay one screen apart');
 if(p===255)assert.equal(positions.new,0,'incoming card ends centered');
}
assert.match(source,/LV_LABEL_LONG_DOT/);assert.match(source,/if \(!strcmp\(displayed, pendingId\)\) showMetadata\(\)/,'heartbeats update labels without motion');
assert.match(source,/powerDisplaySleeping\(\).*networkOtaActive\(\)/);
assert.match(main,/mediaViewState\([^;]+;\s*iconSetTarget/,'metadata must be staged before selecting its icon');
assert.match(main,/mediaViewSwipe\(/,'swipe direction must reach media animation');
assert.match(icons,/captureCurrent\(\);\s*memcpy\(renderedSprite, card.data/,'snapshot outgoing cache image before replacing pixels');
assert.match(icons,/captureCurrent\(\);\s*memcpy\(pixels, raw/,'snapshot outgoing received image before replacing pixels');
assert.match(main,/volumeArc = lv_arc_create\(mediaViewContent\(\)\)/,'volume arc must move with incoming card');
assert.match(source,/lv_arc_set_value\(oldArc, lv_arc_get_value\(currentArc\)\)/,'outgoing card must retain its own volume');
assert.match(icons,/iconClip565Circle\(renderedSprite/,'square fallback art needs a precomputed safe circular clip');
assert.doesNotMatch(icons,/lv_obj_set_style_clip_corner\(holder, true/,'swipe frames must not rerasterize the circular mask');
assert.doesNotMatch(source,/lv_obj_set_style_opa\(/,'avoid container compositing buffers');
console.log('Media view passed: compact centered master layout, title/dock separation, both swipe directions/allframes, staging and safe old-pixel capture.');

assert.match(source,/lv_snapshot_take_to_buf\(content, LV_IMG_CF_TRUE_COLOR/,'prepare whole card with actual LVGL8 snapshot API');
assert.match(source,/memcpy\(oldFrame, currentFrame, SnapshotBytes\)/,'outgoing card owns immutable complete pixels');
assert.match(source,/if \(!snapshotDirty && snapshotReady\) return true/,'unchanged heartbeats reuse prepared frame');
assert.doesNotMatch(source.slice(start+1,end),/lv_obj_set_x\((content|outgoing),/,'animation moves only native bitmap cards');
assert.match(source,/mediaSnapshotCount/);assert.match(source,/mediaSnapshotUs/);assert.match(source,/mediaSnapshotErrors/);
assert.match(read('../config/lv_conf.h'),/#define LV_USE_SNAPSHOT 1/);

function functionBody(name){const match=new RegExp('\\b'+name+'\\([^;{}]*\\)\\s*\\{').exec(source);assert.ok(match,name);let begin=source.indexOf('{',match.index),end=begin+1,depth=1;for(;depth;end++){if(source[end]==='{')depth++;if(source[end]==='}')depth--;}return source.slice(begin+1,end-1);}
const ensureCode=functionBody('ensureCurrentSnapshot').replace(/\bconst (?:uint32_t|lv_res_t)\s+/g,'const ').replace(/\(uint32_t\)/g,'').replace(/&currentFrameDescriptor/g,'currentFrameDescriptor');
const ensure=new Function('env','with(env){'+ensureCode+'}');
const scene={hidden:true,x:71,y:3},bitmap={hidden:true},previous=new Uint8Array([9,9]);
let snapshotCalls=0,liveValue=5,clock=0,fail=false;
const snapshotEnv={snapshotsAvailable:true,snapshotDirty:true,snapshotReady:false,snapshotErrors:0,snapshotCount:0,snapshotUs:0,
 content:scene,currentCardImage:bitmap,currentFrameDescriptor:{header:{}},currentFrame:new Uint8Array(2),SnapshotBytes:2,
 LV_OBJ_FLAG_HIDDEN:1,LV_IMG_CF_TRUE_COLOR:1,LV_RES_OK:0,esp_timer_get_time:()=>++clock,
 lv_obj_set_pos:(o,x,y)=>Object.assign(o,{x,y}),lv_obj_clear_flag:o=>o.hidden=false,lv_obj_add_flag:o=>o.hidden=true,
 lv_obj_update_layout(){},lv_img_cache_invalidate_src(){},lv_img_set_src(){},lv_obj_invalidate(){},finish(){},
 lv_snapshot_take_to_buf(object,format,descriptor,buffer,bytes){
  snapshotCalls++;assert.equal(object.hidden,false,'scene visible only during synchronous snapshot');assert.deepEqual([object.x,object.y],[0,0]);
  assert.equal(bytes,2);if(fail)return -1;buffer.fill(liveValue);descriptor.header={w:360,h:360};return 0;
 }
};
assert.equal(ensure(snapshotEnv),true);assert.equal(scene.hidden,true);assert.equal(bitmap.hidden,false);
assert.equal(snapshotEnv.snapshotCount,1);assert.deepEqual(Array.from(snapshotEnv.currentFrame),[5,5]);
assert.equal(ensure(snapshotEnv),true);assert.equal(snapshotCalls,1,'unchanged state never snapshots again');
snapshotEnv.snapshotDirty=true;liveValue=7;assert.equal(ensure(snapshotEnv),true);assert.equal(snapshotCalls,2);
assert.deepEqual(Array.from(previous),[9,9],'old buffer stays immutable when current scene refreshes');
fail=true;snapshotEnv.snapshotDirty=true;assert.equal(ensure(snapshotEnv),false);
assert.equal(snapshotEnv.snapshotErrors,1);assert.equal(scene.hidden,false,'snapshot failure leaves live scene visible');assert.equal(bitmap.hidden,true);
assert.equal(ensure(snapshotEnv),false);assert.equal(snapshotCalls,3,'failed mode does not allocate/retry every animation frame');
const captureBody=functionBody('mediaViewCapture'),commitBody=functionBody('mediaViewCommit'),loopBody=functionBody('mediaViewLoop');
assert.ok(captureBody.indexOf('ensureCurrentSnapshot')<captureBody.indexOf('memcpy(oldFrame'),'capture resolves dirty state before freezing outgoing pixels');
assert.doesNotMatch(commitBody,/lv_anim_start/,'commit waits for caller to apply volume');
assert.ok(loopBody.indexOf('ensureCurrentSnapshot')<loopBody.indexOf('lv_anim_start'),'snapshot completes before bitmap animation starts');
console.log('Media snapshot lifecycle passed: dirty preparation, unchanged reuse, native scene geometry, hidden vectors, failure fallback and snapshot-before-motion ordering.');
