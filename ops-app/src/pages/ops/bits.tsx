import { Badge } from '../../components/ui';
import type { Task } from '../../data/types';

export function PriorityBadge({ p }: { p: Task['priority'] }) {
  return <Badge tone={p === 'high' ? 'bad' : p === 'medium' ? 'warn' : undefined}>{p === 'high' ? 'High' : p === 'medium' ? 'Medium' : 'Low'}</Badge>;
}
