import { useId, useState } from 'react';

// Lightweight SVG charts, monochrome to match the design. All charts scale to
// their container width (viewBox) and take plain number arrays.

export function Sparkline({ values, height = 40, stroke = 'currentColor' }: { values: number[]; height?: number; stroke?: string }) {
  if (values.length < 2) return <svg height={height} />;
  const w = 200;
  const max = Math.max(...values);
  const min = Math.min(...values);
  const span = max - min || 1;
  const pts = values.map((v, i) => `${(i / (values.length - 1)) * w},${height - 4 - ((v - min) / span) * (height - 8)}`);
  return (
    <svg viewBox={`0 0 ${w} ${height}`} width="100%" height={height} preserveAspectRatio="none" aria-hidden>
      <polyline points={pts.join(' ')} fill="none" stroke={stroke} strokeWidth={1.6} vectorEffect="non-scaling-stroke" strokeLinejoin="round" strokeLinecap="round" />
    </svg>
  );
}

export interface Series {
  label: string;
  values: number[];
  muted?: boolean; // drawn as a light secondary line
}

export function AreaChart({ labels, series, height = 200, format = (n: number) => String(Math.round(n)) }: { labels: string[]; series: Series[]; height?: number; format?: (n: number) => string }) {
  const gid = useId().replace(/:/g, '');
  const [hover, setHover] = useState<number | null>(null);
  const w = 600;
  const padL = 44;
  const padB = 22;
  const padT = 10;
  const all = series.flatMap((s) => s.values);
  const max = Math.max(1, ...all) * 1.1;
  const n = labels.length;
  const x = (i: number) => padL + (n <= 1 ? 0 : (i / (n - 1)) * (w - padL - 8));
  const y = (v: number) => padT + (1 - v / max) * (height - padT - padB);
  const ticks = [0, 0.25, 0.5, 0.75, 1].map((f) => f * max);
  return (
    <div style={{ position: 'relative' }}>
      <svg viewBox={`0 0 ${w} ${height}`} width="100%" height={height} preserveAspectRatio="none" role="img" aria-label={series.map((s) => s.label).join(', ')}
        onMouseLeave={() => setHover(null)}
        onMouseMove={(e) => {
          const r = (e.currentTarget as SVGSVGElement).getBoundingClientRect();
          const px = ((e.clientX - r.left) / r.width) * w;
          const i = Math.round(((px - padL) / (w - padL - 8)) * (n - 1));
          setHover(Math.max(0, Math.min(n - 1, i)));
        }}>
        <defs>
          <linearGradient id={`g${gid}`} x1="0" x2="0" y1="0" y2="1">
            <stop offset="0" stopColor="var(--ink)" stopOpacity="0.16" />
            <stop offset="1" stopColor="var(--ink)" stopOpacity="0.02" />
          </linearGradient>
        </defs>
        {ticks.map((t, i) => (
          <g key={i}>
            <line x1={padL} x2={w} y1={y(t)} y2={y(t)} stroke="var(--line)" vectorEffect="non-scaling-stroke" />
            <text x={padL - 6} y={y(t) + 3} textAnchor="end" fontSize="10" fill="var(--muted)">{format(t)}</text>
          </g>
        ))}
        {series.map((s, si) => {
          const line = s.values.map((v, i) => `${x(i)},${y(v)}`).join(' ');
          return (
            <g key={si}>
              {!s.muted && <polygon points={`${x(0)},${y(0)} ${line} ${x(s.values.length - 1)},${y(0)}`} fill={`url(#g${gid})`} />}
              <polyline points={line} fill="none" stroke={s.muted ? 'var(--line-strong)' : 'var(--ink)'} strokeWidth={s.muted ? 1.4 : 1.8} strokeDasharray={s.muted ? '4 4' : undefined} vectorEffect="non-scaling-stroke" strokeLinejoin="round" />
            </g>
          );
        })}
        {labels.map((l, i) => (i % Math.ceil(n / 7) === 0 || i === n - 1 ? <text key={i} x={x(i)} y={height - 6} textAnchor={i === n - 1 ? "end" : i === 0 ? "start" : "middle"} fontSize="10" fill="var(--muted)">{l}</text> : null))}
        {hover !== null && <line x1={x(hover)} x2={x(hover)} y1={padT} y2={height - padB} stroke="var(--ink)" strokeOpacity={0.3} vectorEffect="non-scaling-stroke" />}
      </svg>
      {hover !== null && (
        <div className="card" style={{ position: 'absolute', top: 0, left: `${(x(hover) / w) * 100}%`, transform: `translateX(${hover > n / 2 ? '-105%' : '5%'})`, padding: '6px 10px', pointerEvents: 'none', fontSize: 12, boxShadow: 'var(--shadow-lg)' }}>
          <div className="muted tiny">{labels[hover]}</div>
          {series.map((s) => (
            <div key={s.label} className="num"><b>{format(s.values[hover] ?? 0)}</b> <span className="muted">{s.label}</span></div>
          ))}
        </div>
      )}
    </div>
  );
}

export function BarChart({ labels, values, height = 200, highlightLast = true, format = (n: number) => String(Math.round(n)) }: { labels: string[]; values: number[]; height?: number; highlightLast?: boolean; format?: (n: number) => string }) {
  const [hover, setHover] = useState<number | null>(null);
  const max = Math.max(1, ...values) * 1.1;
  const padB = 22;
  return (
    <div style={{ display: 'flex', alignItems: 'flex-end', gap: 6, height, paddingBottom: 0 }} role="img" aria-label="Bar chart">
      {values.map((v, i) => {
        const h = ((height - padB) * v) / max;
        const last = highlightLast && i === values.length - 1;
        return (
          <div key={i} style={{ flex: 1, display: 'flex', flexDirection: 'column', alignItems: 'center', gap: 4, minWidth: 0, position: 'relative' }} onMouseEnter={() => setHover(i)} onMouseLeave={() => setHover(null)}>
            {hover === i && <div className="tiny num" style={{ position: 'absolute', bottom: h + padB + 4, background: 'var(--inverse)', color: 'var(--inverse-ink)', padding: '2px 6px', borderRadius: 6, whiteSpace: 'nowrap' }}>{format(v)}</div>}
            <div style={{ width: '100%', maxWidth: 22, height: Math.max(2, h), background: last ? 'var(--ink)' : 'color-mix(in srgb, var(--ink) 55%, var(--surface-2))', borderRadius: 6, transition: 'height .4s' }} />
            <div className="tiny muted ellipsis" style={{ height: padB - 4, maxWidth: '100%' }}>{labels[i]}</div>
          </div>
        );
      })}
    </div>
  );
}

// Horizontal bar used for "hours by person" style lists.
export function HBar({ value, max, accent }: { value: number; max: number; accent?: boolean }) {
  return (
    <div style={{ height: 8, background: 'var(--surface-2)', borderRadius: 999, overflow: 'hidden', flex: 1 }}>
      <div style={{ width: `${Math.min(100, (value / (max || 1)) * 100)}%`, height: '100%', background: accent ? 'var(--accent)' : 'var(--ink)', borderRadius: 999, transition: 'width .4s' }} />
    </div>
  );
}
