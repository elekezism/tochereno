import { useState } from 'react';

// Week bars: last bar darkest (like the reel), supports negative values (profit),
// animates height when values change.
export function Bars({ labels, values, height = 210, format }: { labels: string[]; values: number[]; height?: number; format: (n: number) => string }) {
  const [hover, setHover] = useState<number | null>(null);
  const max = Math.max(0, ...values);
  const min = Math.min(0, ...values);
  const span = max - min || 1;
  const area = height - 22;
  const zeroFromBottom = (-min / span) * area;
  return (
    <div className="bars" style={{ height }} role="img" aria-label={labels.map((l, i) => `${l}: ${format(values[i] ?? 0)}`).join(', ')}>
      {values.map((v, i) => {
        const h = Math.max(3, (Math.abs(v) / span) * area * 0.94);
        const bottom = v >= 0 ? zeroFromBottom : zeroFromBottom - h;
        return (
          <div key={i} className="bar-col" onMouseEnter={() => setHover(i)} onMouseLeave={() => setHover(null)}>
            <div className="bar-area">
              {hover === i && <div className="bar-tip" style={{ bottom: bottom + h + 6, top: 'auto', transform: 'translate(-50%, 0)' }}>{format(v)}</div>}
              <div className={`bar ${i === values.length - 1 ? 'last' : ''} ${v < 0 ? 'neg' : ''}`} style={{ height: h, bottom: Math.max(0, bottom) }} />
            </div>
            <div className="bar-label">{labels[i]}</div>
          </div>
        );
      })}
      {min < 0 && <div className="zero" style={{ bottom: 22 + zeroFromBottom }} />}
    </div>
  );
}
