const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const source=fs.readFileSync(path.join(__dirname,'../MediaKnob/icon_bsp.cpp'),'utf8');
function body(name){const m=new RegExp(`\\b${name}\\([^;{}]*\\)\\s*\\{`).exec(source);assert.ok(m,`${name} exists`);let start=source.indexOf('{',m.index),end=start+1,depth=1;for(;depth;end++){if(source[end]==='{')depth++;if(source[end]==='}')depth--;}return source.slice(start+1,end-1);}
const native=body('showNativeSprite');
assert.doesNotMatch(native,/iconResample565|iconClip565Circle/,'cache display must not prepare already rendered pixels again');
const select=body('iconSetTarget').replace(/for \(auto &card : cards\)/g,'for (const card of cards)').replace(/strlcpy\((\w+), ([^,]+), sizeof\(\1\)\)/g,'$1 = $2').replace(/memcpy\(renderedSprite, card.data, card.bytes\)/g,'renderedSprite.set(card.data.slice(0, card.bytes))');
const translated=select.replace(/(currentHash|expectedTransfer)\[0\] = 0/g, '$1 = \"\"');
const execute=new Function('env','selected','with(env){'+translated+'}');
let captures=0,commits=0;
const raw=new Uint8Array([0xf8,0,0x07,0xe0]),rendered=new Uint8Array(8).fill(9);
const env={target:'initial',receiving:true,currentHash:'old',expectedTransfer:'inflight',useCounter:0,pixels:raw,renderedSprite:rendered,
 cards:[{target:'app',hash:'raw-app-hash',data:new Uint8Array([1,2,3,4,5,6,7,8]),bytes:8,size:2,used:0},{target:'master',hash:'raw-master-hash',data:new Uint8Array([8,7,6,5,4,3,2,1]),bytes:8,size:2,used:0}],
 strcmp:(a,b)=>a===b?0:1,captureCurrent(){captures++;},showPixels(){throw Error('cache hit invoked resampling');},iconResample565(){throw Error('cache hit invoked resampling');},
 showNativeSprite(size,bytes){commits++;assert.equal(size,2);assert.equal(bytes,8);assert.deepEqual(rendered,env.cards.find(c=>c.target===env.target).data);}
};
for(let i=0;i<20;i++)execute(env,i%2?'master':'app');
assert.equal(captures,20);assert.equal(commits,20);assert.equal(env.useCounter,20);
assert.deepEqual(raw,new Uint8Array([0xf8,0,0x07,0xe0]),'cache swaps leave last verified raw image unchanged');
assert.equal(env.currentHash,'raw-master-hash');assert.equal(env.receiving,false);assert.equal(env.expectedTransfer,'');
execute(env,'master');assert.equal(commits,20,'selecting current target does not commit again');
assert.match(body('cachePixels'),/memcpy\(slot->data, renderedSprite, descriptor.data_size\)/,'store final prepared bytes');
assert.match(body('cachePixels'),/slot->size = descriptor.header.w/,'store native descriptor size');
console.log('Native icon cache passed: actual selection branch swaps20sprites without resampling, retains raw hash identities/raw bytes, clears transfers, captures outgoing and preserves dimensions.');
