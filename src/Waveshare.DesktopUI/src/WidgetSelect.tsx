import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from '@/components/ui/select'

type Option = { value: string; label: string }
const rootValue = ':'

export default function WidgetSelect({ id, value, options, onChange }: {
  id: string
  value: string
  options: Option[]
  onChange: (value: string) => void
}) {
  return <Select value={value || rootValue} onValueChange={next => onChange(next === rootValue ? '' : next)}>
    <SelectTrigger id={id} className="widget-select-trigger" title={options.find(option => option.value === value)?.label}>
      <SelectValue placeholder="Выберите карточку" />
    </SelectTrigger>
    <SelectContent className="widget-select-content" position="popper" align="start" sideOffset={2}>
      {options.map(option => <SelectItem key={option.value} value={option.value || rootValue}>{option.label}</SelectItem>)}
    </SelectContent>
  </Select>
}
