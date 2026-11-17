import { Monitor } from 'lucide-react'
import type { Channel, Snapshot } from './bridge'

export default function KnobPreview({ selected, media }: { selected?: Channel; media: Snapshot['media'] }) {
  const master = !selected || selected.id === 'master'
  const closed = media.playback === 'Closed'
  const title = closed ? 'Ничего не играет' : media.title.trim() || 'Без названия'
  const artist = closed ? '' : media.artist
  return <div className="knob-preview">
    <div key={selected?.id ?? 'master'} className={`knob-screen-content ${master ? 'knob-master' : 'knob-application'}`}>
      <div className="knob-art-viewport">
        {selected?.iconUrl ? <img className="knob-source-icon" src={selected.iconUrl} alt="Выбранный источник" /> : <Monitor className="knob-source-icon knob-fallback-icon" aria-label="Выбранный источник" />}
      </div>
      {master && <><div className="knob-track-title" title={title}>{title}</div><div className="knob-track-artist" title={artist}>{artist}</div></>}
      <svg className="knob-volume-ring" viewBox="0 0 240 240" aria-hidden="true">
      <path d="M49.936 203.499 A109 109 0 1 1 190.064 203.499" className="ring-track" />
      <path d="M49.936 203.499 A109 109 0 1 1 190.064 203.499" className="ring-value" pathLength="100" strokeDasharray={`${selected?.volume ?? 0} 100`} />
      </svg>
    </div>
  </div>
}
