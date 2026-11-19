const widths = [260, 252]
const height = 24
const emoji = /[\p{Extended_Pictographic}\p{Regional_Indicator}\uFE0F\u20E3]/u
const segmenter = new Intl.Segmenter(undefined, { granularity: 'grapheme' })

export function renderMediaRows(title: string, artist: string) {
  return [title, artist].map((text, row) => {
    if (!emoji.test(text)) return null
    const width = widths[row]
    const canvas = document.createElement('canvas')
    canvas.width = width
    canvas.height = height
    const context = canvas.getContext('2d', { alpha: false })
    if (!context) return null
    context.fillStyle = '#09090b'
    context.fillRect(0, 0, width, height)
    context.font = '18px "Segoe UI", "Segoe UI Emoji", sans-serif'
    context.textAlign = 'center'
    context.textBaseline = 'middle'
    context.fillStyle = row ? '#a1a1aa' : '#fafafa'
    if (context.measureText(text).width > width - 4) {
      let prefix = ''
      for (const {segment} of segmenter.segment(text)) {
        if (context.measureText(prefix + segment + '…').width > width - 4) break
        prefix += segment
      }
      text = prefix + '…'
    }
    context.fillText(text, width / 2, height / 2 + 1)
    const rgba = context.getImageData(0, 0, width, height).data
    const pixels = new Uint8Array(width * height * 2)
    for (let pixel = 0; pixel < width * height; pixel++) {
      const offset = pixel * 4
      const color = ((rgba[offset] & 0xf8) << 8) | ((rgba[offset + 1] & 0xfc) << 3) | (rgba[offset + 2] >> 3)
      pixels[pixel * 2] = color >> 8
      pixels[pixel * 2 + 1] = color & 0xff
    }
    return btoa(String.fromCharCode(...pixels))
  })
}
