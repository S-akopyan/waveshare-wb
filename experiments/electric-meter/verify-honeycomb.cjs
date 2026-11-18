const { chromium } = require(process.env.PLAYWRIGHT_MODULE || 'C:/Waveshare/src/Waveshare.DesktopUI/node_modules/playwright');
const assert = require('node:assert/strict');
const path = require('node:path');

(async () => {
  const browser = await chromium.launch({channel:'chrome',headless:true});
  try {
    const page = await browser.newPage({viewport:{width:1200,height:850}});
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    await page.goto('http://127.0.0.1:4186');
    await page.waitForFunction(() => window.honeycombState?.groups.length > 1);
    const canvas = page.getByTestId('honeycomb-canvas');
    const box = await canvas.boundingBox();
    const tap = ({x,y}) => page.mouse.click(box.x+x*box.width/360,box.y+y*box.height/360,{delay:80});
    const grid = await page.evaluate(() => window.honeycombState);
    assert.equal(grid.groups.filter(g=>g.visible).length,1);
    assert(!grid.items.some(n=>n.id.startsWith('meter-')));
    await page.screenshot({path:path.join(__dirname,'../../artifacts/islands-preview.png')});
    const work = grid.groups.find(g=>g.visible);
    await tap(work);
    await page.waitForFunction(() => window.honeycombState.zoom > 1 && window.honeycombState.cacheHits > 0);
    await canvas.evaluate(el=>{for(let i=0;i<25;i++)el.dispatchEvent(new WheelEvent('wheel',{deltaY:-100,cancelable:true}));});
    await page.waitForFunction(()=>window.honeycombState.zoom>1.95&&window.honeycombState.focusedDevice);
    const before = await page.evaluate(() => window.honeycombState);
    assert(!before.groups.some(g=>g.visible));
    assert(before.items.some(n=>n.id===before.focusedDevice));
    await page.screenshot({path:path.join(__dirname,'../../artifacts/islands-device-focus.png')});
    const item = before.items.filter(n=>Math.hypot(n.x-180,n.y-180)<108).sort((a,b)=>b.size-a.size)[0];
    await tap(item);
    await page.waitForFunction(id => window.honeycombOpened===id,item.id);
    await page.getByRole('button',{name:'Вернуться к обзору'}).click();
    await page.waitForFunction(() => window.honeycombState.shown);
    assert((await page.evaluate(() => window.honeycombState.zoom))>=1);
    const focused = await page.evaluate(() => window.honeycombState);
    await canvas.evaluate(el=>{for(let i=0;i<50;i++)el.dispatchEvent(new WheelEvent('wheel',{deltaY:100,cancelable:true}));});
    await page.waitForFunction(()=>window.honeycombState.zoom<=.121&&!window.honeycombState.focusedDevice&&window.honeycombState.groups.some(g=>g.visible));
    const far = await page.evaluate(()=>window.honeycombState);
    assert(Math.hypot(far.panX-focused.panX,far.panY-focused.panY)<1);
    await page.goto('http://127.0.0.1:4186/meters');
    await page.waitForFunction(() => window.meterState?.card==='electricity');
    assert.deepEqual(errors,[]);
    console.log('PASS: visible island headings, heading focus, scaled cache reuse, direct device entry, camera return and separate meter preview');
  } finally {
    await browser.close();
  }
})().catch(error=>{console.error(error);process.exitCode=1;});
