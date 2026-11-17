const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const folder=path.join(__dirname,'../MediaKnob'),icons=fs.readFileSync(path.join(folder,'icon_bsp.cpp'),'utf8');
assert.match(icons,/iconResample565\(/,'image commits must pre-resample instead of zooming every animation frame');
function body(text,name){const m=new RegExp(`\\b${name}\\([^;{}]*\\)\\s*\\{`).exec(text);assert.ok(m,name);let start=text.indexOf('{',m.index),end=start+1,depth=1;for(;depth;end++){if(text[end]==='{')depth++;if(text[end]==='}')depth--;}return text.slice(start+1,end-1);}
const header=fs.readFileSync(path.join(folder,'icon_resample565.h'),'utf8');
function js(name,args){return new Function(...args,body(header,name).replace(/\b(?:const )?(?:int|size_t|uint32_t|uint16_t|uint8_t|bool)\s+/g,'let ').replace(/\((?:uint32_t|uint16_t|uint8_t|size_t)\)/g,'').replace(/\bNULL\b/g,'null').replace(/([\w ()*+.-]+) \/ 256/g,'Math.floor($1 / 256)'));}
const read=js('iconRead565',['source','offset']);
const channel=js('iconBilinearChannel',['a','b','c','d','fx','fy']);
const scale=new Function('iconRead565','iconBilinearChannel','return '+js('iconResample565',['source','sourceBytes','sourceSize','destination','destinationBytes','destinationSize']).toString())(read,channel);
const encode=values=>Uint8Array.from(values.flatMap(v=>[v>>8,v&255]));
function resample(values,src,dst){const input=encode(values),output=new Uint8Array(dst*dst*2);assert.equal(scale(input,input.length,src,output,output.length,dst),true);return {input,output,values:Array.from({length:dst*dst},(_,i)=>read(output,i*2))};}
for(const color of [0,0xffff,0xf800,0x07e0,0x001f])assert.deepEqual(resample([color],1,9).values,new Array(81).fill(color),'solid RGB565 color and opaque big endian bytes');
const square=[0xf800,0x07e0,0x001f,0xffff];
assert.deepEqual(resample(square,2,2).values,square,'identity is byte exact');
const up=resample(square,2,3).values;
assert.deepEqual([up[0],up[2],up[6],up[8]],square,'corners align');
assert.equal(up[4],0x8410,'bilinear center averages channels, not packed color bits');
assert.deepEqual(resample([0xf800,0,0,0,0x07e0,0,0,0,0x001f],3,2).values,[0xf800,0,0,0x001f],'downsample endpoints');
for(const src of [48,96,320])for(const dst of [176,264]){
 const raw=new Uint8Array(src*src*2).fill(0);for(let i=0;i<raw.length;i+=2)raw[i]=0xf8;
 const original=raw.slice(),out=new Uint8Array(dst*dst*2+4).fill(0x55);
 assert.equal(scale(raw,raw.length,src,out,dst*dst*2,dst),true);assert.deepEqual(raw,original,'wire/hash/cache bytes remain unchanged');
 assert.deepEqual(out.slice(dst*dst*2),new Uint8Array(4).fill(0x55),'bounded destination');
 for(let i=0;i<dst*dst*2;i+=2){assert.equal(out[i],0xf8);assert.equal(out[i+1],0);}
}
for(const [ss,sb,ds,db]of [[0,8,2,8],[321,8,2,8],[2,7,2,8],[2,8,265,8],[2,8,2,7]]){const out=new Uint8Array(8).fill(17);assert.equal(scale(new Uint8Array(8),sb,ss,out,db,ds),false);assert.deepEqual(out,new Uint8Array(8).fill(17));}
assert.match(icons,/lv_img_set_zoom\(object, 256\)/,'both sprites render without repeated transforms');
assert.match(icons,/memcpy\(outgoingPixels, descriptor.data, descriptor.data_size\)/,'outgoing snapshot owns rendered pixels');
assert.match(icons,/descriptor.data = renderedSprite/);
console.log('RGB565 pre-resample passed: endian/channel colors, identity, bilinear midpoint, endpoints, all wire/layout sizes, bounds, raw immutability and native-size LVGL sprites.');

const clip=js('iconClip565Circle',['sprite','size','left','top']);
for(const [left,top,size]of [[48,48,264],[92,48,176]]){
 const sprite=encode(new Array(size*size).fill(0xf800));
 clip(sprite,size,left,top);
 for(let y=0;y<size;y++)for(let x=0;x<size;x++){
  const dx=left+x-180,dy=top+y-180;
  assert.equal(read(sprite,(y*size+x)*2),dx*dx+dy*dy>148*148?0x0841:0xf800,'safe circle exactly matches card coordinates');
 }
 assert.equal(read(sprite,((180-top)*size+180-left)*2),0xf800,'center art remains untouched');
}
assert.doesNotMatch(icons,/lv_obj_set_style_clip_corner\(holder, true/);
console.log('RGB565 preclip passed: both layouts, all pixels inside/outside radius148, RGB565 background bytes and unchanged center.');
