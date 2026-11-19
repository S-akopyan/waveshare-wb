import { Card } from '@/components/ui/card'
import { Label } from '@/components/ui/label'
import { LampDesk } from 'lucide-react'
import WidgetSelect from './WidgetSelect'
import type { WidgetProfile } from './widgets'

export default function OverviewDisplaySettings({ size = 18, onChange }: {
  size?: WidgetProfile['overviewTextSize']
  onChange: (size: WidgetProfile['overviewTextSize']) => void
}) {
  return <Card className="widget-broker display-profile">
    <div className="field">
      <Label htmlFor="overview-text-size">Размер подписей на панели</Label>
      <WidgetSelect id="overview-text-size" value={String(size)}
        options={[{ value: '16', label: 'Компактный' }, { value: '18', label: 'Обычный' }, { value: '22', label: 'Крупный' }]}
        onChange={value => onChange(value === '16' ? 16 : value === '22' ? 22 : undefined)} />
    </div>
    <div className="display-caption-preview" aria-label="Предпросмотр подписей">
      <LampDesk aria-hidden="true" />
      <div><small>Освещение</small><span style={{ fontSize: size }}>Рабочий стол</span></div>
    </div>
  </Card>
}
