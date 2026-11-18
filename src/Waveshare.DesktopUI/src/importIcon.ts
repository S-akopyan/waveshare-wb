type Point = [number, number]

export function decodeIcon(data: string): Point[][] {
  return data.split('.').map(line => Array.from({ length: line.length / 2 }, (_, i) =>
    [line.charCodeAt(i * 2) - 65, line.charCodeAt(i * 2 + 1) - 65]))
}

const shapes: Record<string, string[]> = {
  line: ['x1','y1','x2','y2'], polyline: ['points'], polygon: ['points'],
  circle: ['cx','cy','r'], ellipse: ['cx','cy','rx','ry'], rect: ['x','y','width','height','rx','ry'], path: ['d'],
}

// Approximate curves on the device's 48-unit grid, preserving corners.
function simplify(points: Point[], tolerance: number): Point[] {
  const a=points[0], b=points[points.length-1], dx=b[0]-a[0], dy=b[1]-a[1]
  let worst=tolerance, split=0
  for(let i=1;i<points.length-1;i++){
    const [x,y]=points[i]
    const t=Math.max(0,Math.min(1,((x-a[0])*dx+(y-a[1])*dy)/(dx*dx+dy*dy || 1)))
    const distance=Math.hypot(x-a[0]-dx*t,y-a[1]-dy*t)
    if(distance>worst){worst=distance;split=i}
  }
  return split ? [...simplify(points.slice(0,split+1),tolerance).slice(0,-1),...simplify(points.slice(split),tolerance)] : [a,b]
}

export async function importIcon(file: File): Promise<string> {
  if(file.size>32768)throw new Error('Максимальный размер SVG — 32 КБ.')
  const svg=new DOMParser().parseFromString(await file.text(),'image/svg+xml').documentElement
  if(svg.localName!=='svg'||svg.querySelector('parsererror'))throw new Error('Выберите корректный SVG-файл.')
  const lines: Point[][]=[]
  for(const element of [svg,...svg.querySelectorAll('*')]){
    if(['title','desc'].includes(element.localName))continue
    if(['transform','style','clip-path','mask'].some(k=>element.hasAttribute(k)))
      throw new Error('Перед экспортом примените трансформации и удалите стили и маски.')
    if(element===svg||element.localName==='g')continue
    const attrs=Object.hasOwn(shapes,element.localName) ? shapes[element.localName] : undefined
    if(!attrs || lines.length===8)throw new Error('Допустимо до 8 контуров SVG без текста и изображений.')
    const shape=document.createElementNS('http://www.w3.org/2000/svg',element.localName) as SVGGeometryElement
    for(const key of attrs)if(element.hasAttribute(key))shape.setAttribute(key,element.getAttribute(key)!)
    if(shape.localName==='path' && (shape.getAttribute('d')?.match(/[mM]/g)?.length??0)!==1)
      throw new Error('Разделите составной путь на отдельные контуры.')
    const measure=document.createElementNS('http://www.w3.org/2000/svg','svg')
    measure.setAttribute('aria-hidden','true')
    measure.style.cssText='position:fixed;left:-10000px;pointer-events:none;opacity:0'
    measure.append(shape)
    document.body.append(measure)
    try{
      const length=shape.getTotalLength()
      if(!(length>0 && Number.isFinite(length)))throw new Error('В SVG есть пустой контур.')
      lines.push(Array.from({length:161},(_,i)=>{const p=shape.getPointAtLength(length*i/160);return [p.x,p.y]}))
    }finally{measure.remove()}
  }
  if(!lines.length)throw new Error('SVG не содержит контуров.')
  const points=lines.flat(), xs=points.map(p=>p[0]), ys=points.map(p=>p[1])
  const left=Math.min(...xs),top=Math.min(...ys),w=Math.max(...xs)-left,h=Math.max(...ys)-top
  const scale=40/Math.max(w,h)
  if(!Number.isFinite(scale))throw new Error('Проверьте размеры значка.')
  return lines.map(line=>{
    const normalized:Point[]=line.map(([x,y])=>[(x-left-w/2)*scale+24,(y-top-h/2)*scale+24])
    const result=simplify(normalized,0.65)
    if(result.length>20)throw new Error('Слишком сложный контур. Упростите его до 20 точек.')
    return result.map(([x,y])=>String.fromCharCode(65+Math.round(x),65+Math.round(y))).join('')
  }).join('.')
}
