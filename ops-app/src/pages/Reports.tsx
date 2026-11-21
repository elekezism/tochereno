import { useMemo, useState } from 'react';
import { Link } from 'react-router-dom';
import { Download } from 'lucide-react';
import { useStore } from '../data/store';
import { Avatar, Badge, Card, EmptyState, PageHeader, Progress, Segmented, stageTone, useToast } from '../components/ui';
import { AreaChart, HBar } from '../components/charts';
import { addDays, fmtDate, fmtMoney, fmtNumber, lineItemsSubtotal, startOfWeek, today } from '../lib/format';
import { Kpi, deltaPct } from './biz/shared';
import { Bars } from './biz/Bars';
import { downloadFile, invoiceTotal, isOpenInvoice, toCsv } from './biz/util';

type Tab = 'hours' | 'revenue' | 'costs' | 'profit';
type Range = '4w' | '12w';

const TAB_LABEL: Record<Tab, string> = { hours: 'Hours logged', revenue: 'Revenue', costs: 'Costs', profit: 'Profit' };

interface Day { hours: number; labour: number; revenue: number; billed: number; expenses: number }
const EMPTY: Day = { hours: 0, labour: 0, revenue: 0, billed: 0, expenses: 0 };

export default function Reports() {
  const { db } = useStore();
  const toast = useToast();
  const cur = db.settings.currency;
  const [tab, setTab] = useState<Tab>('hours');
  const [range, setRange] = useState<Range>('4w');
  const N = range === '4w' ? 4 : 12;
  const t = today();
  const thisWeek = startOfWeek(t);
  const start = addDays(thisWeek, -7 * (N - 1));
  const end = addDays(thisWeek, 6);
  const pStart = addDays(start, -7 * N);
  const pEnd = addDays(start, -1);
  const inCur = (d?: string) => !!d && d >= start && d <= end;

  // Per-day totals for every metric.
  const days = useMemo(() => {
    const map = new Map<string, Day>();
    const get = (d: string) => {
      let x = map.get(d);
      if (!x) map.set(d, (x = { ...EMPTY }));
      return x;
    };
    const rate = new Map(db.team.map((m) => [m.id, m.hourlyRate]));
    for (const e of db.timeEntries) {
      const x = get(e.date);
      x.hours += e.hours;
      x.labour += e.hours * (rate.get(e.memberId) ?? 0);
    }
    for (const i of db.invoices) {
      const sub = lineItemsSubtotal(i.lineItems);
      if (i.status === 'Paid' && i.paidDate) get(i.paidDate).revenue += sub;
      if (i.status !== 'Draft') get(i.issueDate).billed += sub;
    }
    for (const e of db.expenses) get(e.date).expenses += e.amount;
    return map;
  }, [db]);

  const metric = (d: Day, k: Tab) => (k === 'hours' ? d.hours : k === 'revenue' ? d.revenue : k === 'costs' ? d.expenses + d.labour : d.revenue - d.expenses - d.labour);
  const sum = (a: string, b: string) => {
    const acc = { ...EMPTY };
    for (let d = a; d <= b; d = addDays(d, 1)) {
      const x = days.get(d);
      if (!x) continue;
      acc.hours += x.hours; acc.labour += x.labour; acc.revenue += x.revenue; acc.billed += x.billed; acc.expenses += x.expenses;
    }
    return acc;
  };
  const now = sum(start, end);
  const prev = sum(pStart, pEnd);

  const weeks = Array.from({ length: N }, (_, w) => addDays(start, 7 * w));
  const weekly = weeks.map((ws) => metric(sum(ws, addDays(ws, 6)), tab));
  const weekLabels = weeks.map((ws) => fmtDate(ws, N > 6 ? { day: 'numeric', month: 'numeric' } : { day: 'numeric', month: 'short' }));

  // Cumulative daily lines: this period (up to today) vs previous period (dashed).
  const chart = useMemo(() => {
    const labels: string[] = [];
    const curVals: number[] = [];
    const prevVals: number[] = [];
    const altVals: number[] = [];
    let c = 0, p = 0, a = 0;
    for (let i = 0; i < 7 * N; i++) {
      const d = addDays(start, i);
      labels.push(fmtDate(d));
      const pd = days.get(addDays(pStart, i)) ?? EMPTY;
      const cd = days.get(d) ?? EMPTY;
      if (tab === 'profit') {
        // Profit view: revenue (solid) vs costs (dashed) for the current period.
        if (d <= t) {
          c += cd.revenue;
          a += cd.expenses + cd.labour;
          curVals.push(c);
          altVals.push(a);
        }
      } else {
        p += metric(pd, tab);
        prevVals.push(p);
        if (d <= t) {
          c += metric(cd, tab);
          curVals.push(c);
        }
      }
    }
    return { labels, curVals, prevVals, altVals };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [days, tab, N, start, pStart, t]);

  const money = (n: number) => fmtMoney(n, cur);
  const compact = (n: number) => fmtMoney(n, cur, true);
  const hrs = (n: number) => `${fmtNumber(n, 0)} h`;
  const fmtTab = tab === 'hours' ? hrs : money;
  const axisFmt = tab === 'hours' ? (n: number) => fmtNumber(n, 0) : compact;

  const activeTeam = db.team.filter((m) => m.active);
  const capacity = activeTeam.reduce((s, m) => s + m.weeklyCapacityHours, 0) * N;
  const costsNow = now.expenses + now.labour;
  const costsPrev = prev.expenses + prev.labour;
  const profitNow = now.revenue - costsNow;
  const profitPrev = prev.revenue - costsPrev;
  const openInv = db.invoices.filter(isOpenInvoice);
  const outstanding = openInv.reduce((s, i) => s + invoiceTotal(i), 0);
  const per = `vs previous ${range}`;

  const kpis = (() => {
    switch (tab) {
      case 'hours':
        return [
          { label: 'Hours logged', value: now.hours, format: hrs, delta: deltaPct(now.hours, prev.hours) },
          { label: 'This week', value: weekly[N - 1] ?? 0, format: hrs, delta: deltaPct(weekly[N - 1] ?? 0, weekly[N - 2] ?? 0), dl: 'vs last week' },
          { label: 'Crew utilisation', value: capacity ? (now.hours / capacity) * 100 : 0, format: (n: number) => `${fmtNumber(n, 0)}%`, foot: `${fmtNumber(capacity, 0)} h capacity` },
          { label: 'Labour cost', value: now.labour, format: money, delta: deltaPct(now.labour, prev.labour), invert: true },
        ];
      case 'revenue':
        return [
          { label: 'Revenue collected', value: now.revenue, format: money, delta: deltaPct(now.revenue, prev.revenue) },
          { label: 'Billed', value: now.billed, format: money, delta: deltaPct(now.billed, prev.billed) },
          { label: 'Outstanding now', value: outstanding, format: money, foot: `${openInv.length} open invoice${openInv.length === 1 ? '' : 's'}` },
          { label: 'Average per week', value: now.revenue / N, format: money, foot: `${db.invoices.filter((i) => i.status === 'Paid' && inCur(i.paidDate)).length} invoices paid` },
        ];
      case 'costs':
        return [
          { label: 'Total costs', value: costsNow, format: money, delta: deltaPct(costsNow, costsPrev), invert: true },
          { label: 'Expenses', value: now.expenses, format: money, delta: deltaPct(now.expenses, prev.expenses), invert: true },
          { label: 'Labour', value: now.labour, format: money, delta: deltaPct(now.labour, prev.labour), invert: true },
          { label: 'Cost per hour worked', value: now.hours ? costsNow / now.hours : 0, format: money, foot: `${hrs(now.hours)} logged` },
        ];
      case 'profit':
        return [
          { label: 'Gross profit', value: profitNow, format: money, delta: deltaPct(profitNow, profitPrev) },
          { label: 'Margin', value: now.revenue ? (profitNow / now.revenue) * 100 : 0, format: (n: number) => `${fmtNumber(n, 1)}%`, foot: prev.revenue ? `${fmtNumber((profitPrev / prev.revenue) * 100, 1)}% previous ${range}` : 'No revenue last period' },
          { label: 'Revenue', value: now.revenue, format: money, delta: deltaPct(now.revenue, prev.revenue) },
          { label: 'Costs', value: costsNow, format: money, delta: deltaPct(costsNow, costsPrev), invert: true },
        ];
    }
  })();

  // ---- By project ----
  const projRows = useMemo(() => {
    const rate = new Map(db.team.map((m) => [m.id, m.hourlyRate]));
    return db.projects
      .map((p) => {
        const te = db.timeEntries.filter((e) => e.projectId === p.id && inCur(e.date));
        const hours = te.reduce((s, e) => s + e.hours, 0);
        const labour = te.reduce((s, e) => s + e.hours * (rate.get(e.memberId) ?? 0), 0);
        const revenue = db.invoices.filter((i) => i.projectId === p.id && i.status === 'Paid' && inCur(i.paidDate)).reduce((s, i) => s + lineItemsSubtotal(i.lineItems), 0);
        const expenses = db.expenses.filter((e) => e.projectId === p.id && inCur(e.date)).reduce((s, e) => s + e.amount, 0);
        const cost = labour + expenses;
        return { p, client: db.clients.find((c) => c.id === p.clientId)?.name ?? '—', hours, revenue, cost, margin: revenue - cost };
      })
      .filter((r) => r.hours || r.revenue || r.cost || r.p.stage === 'In progress' || r.p.stage === 'Punch list');
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [db, start, end]);
  const key = (r: (typeof projRows)[number]) => (tab === 'hours' ? r.hours : tab === 'revenue' ? r.revenue : tab === 'costs' ? r.cost : r.margin);
  const sortedRows = [...projRows].sort((a, b) => key(b) - key(a));
  const maxKey = Math.max(1, ...sortedRows.map((r) => Math.abs(key(r))));
  const totals = sortedRows.reduce((s, r) => ({ hours: s.hours + r.hours, revenue: s.revenue + r.revenue, cost: s.cost + r.cost, margin: s.margin + r.margin }), { hours: 0, revenue: 0, cost: 0, margin: 0 });

  const exportCsv = () => {
    const rows: (string | number)[][] = [['Project', 'Client', 'Stage', 'Progress %', 'Hours', `Revenue (${cur})`, `Cost (${cur})`, `Margin (${cur})`, 'Margin %']];
    for (const r of sortedRows) rows.push([r.p.name, r.client, r.p.stage, r.p.progress, r.hours, r.revenue.toFixed(2), r.cost.toFixed(2), r.margin.toFixed(2), r.revenue ? ((r.margin / r.revenue) * 100).toFixed(1) : '']);
    rows.push(['Total', '', '', '', totals.hours, totals.revenue.toFixed(2), totals.cost.toFixed(2), totals.margin.toFixed(2), totals.revenue ? ((totals.margin / totals.revenue) * 100).toFixed(1) : '']);
    downloadFile(`toche-by-project-${start}-to-${end}.csv`, toCsv(rows), 'text/csv');
    toast('By-project report exported');
  };

  // ---- By person ----
  const people = db.team
    .map((m) => {
      const hours = db.timeEntries.filter((e) => e.memberId === m.id && inCur(e.date)).reduce((s, e) => s + e.hours, 0);
      return { m, hours, cap: m.weeklyCapacityHours * N };
    })
    .filter((x) => x.m.active || x.hours)
    .sort((a, b) => b.hours / (b.cap || 1) - a.hours / (a.cap || 1));

  const chartTotal = tab === 'profit' ? profitNow : metric(now, tab);
  const chartDelta = tab === 'profit' ? deltaPct(profitNow, profitPrev) : deltaPct(metric(now, tab), metric(prev, tab));
  const series = tab === 'profit'
    ? [{ label: 'Revenue', values: chart.curVals }, { label: 'Costs', values: chart.altVals, muted: true }]
    : [{ label: 'This period', values: chart.curVals }, { label: `Previous ${range}`, values: chart.prevVals, muted: true }];
  const hasData = db.timeEntries.length + db.invoices.length + db.expenses.length > 0;

  return (
    <div>
      <PageHeader
        title="Reports"
        subtitle={`${fmtDate(start, { day: 'numeric', month: 'short' })} – ${fmtDate(end, { day: 'numeric', month: 'short', year: 'numeric' })} · compared with the previous ${N} weeks`}
        actions={
          <button className="btn primary" onClick={exportCsv} disabled={!sortedRows.length}>
            <Download size={15} /> Export CSV
          </button>
        }
      />
      <div className="toolbar fade-in">
        <div className="pills" role="tablist" aria-label="Report">
          {(Object.keys(TAB_LABEL) as Tab[]).map((k) => (
            <button key={k} role="tab" aria-selected={tab === k} className={tab === k ? 'on' : ''} onClick={() => setTab(k)}>
              {k === 'hours' ? 'Hours' : TAB_LABEL[k]}
            </button>
          ))}
        </div>
        <div className="biz-tabs">
          <Segmented<Range> value={range} onChange={setRange} options={[{ value: '4w', label: '4w' }, { value: '12w', label: '12w' }]} />
        </div>
      </div>

      {!hasData ? (
        <Card><EmptyState title="Nothing to report yet" hint="Log time, add expenses or mark invoices paid and the numbers appear here." /></Card>
      ) : (
        <>
          <div className="kpis">
            {kpis.map((k, i) => (
              <Kpi key={`${tab}-${i}`} dark={i === 0} label={k.label} value={k.value} format={k.format} delta={'delta' in k ? k.delta : undefined} deltaLabel={'dl' in k ? k.dl : per} foot={('foot' in k ? k.foot : undefined) ?? `No data for previous ${range}`} invertDelta={'invert' in k ? k.invert : false} spark={i === 0 ? weekly : undefined} />
            ))}
          </div>

          <div className="report-main">
            <Card
              title={tab === 'profit' ? 'Revenue vs costs' : TAB_LABEL[tab]}
              subtitle={tab === 'profit' ? 'Cumulative, this period' : 'Cumulative, this period vs previous'}
              action={
                <div className="legend">
                  <span><i />{series[0]!.label}</span>
                  <span><i className="dash" />{series[1]!.label}</span>
                </div>
              }
            >
              <div className="chart-total">
                <span className="big-num">{tab === 'hours' ? hrs(chartTotal) : money(chartTotal)}</span>
                {chartDelta !== null && Number.isFinite(chartDelta) && (
                  <span className="small">
                    <b className="num" style={{ color: (tab === 'costs' ? chartDelta <= 0 : chartDelta >= 0) ? 'var(--good)' : 'var(--bad)' }}>
                      {chartDelta >= 0 ? '+' : '−'}{fmtNumber(Math.abs(chartDelta), 1)}%
                    </b>{' '}
                    <span className="muted">{tab === 'profit' ? 'profit ' : ''}{per}</span>
                  </span>
                )}
              </div>
              <div className="chart-reveal" key={`${tab}-${range}`}>
                <AreaChart labels={chart.labels} series={series} height={230} format={axisFmt} />
              </div>
            </Card>
            <Card title="By week" subtitle={`${TAB_LABEL[tab]} per week`}>
              <div className="chart-total">
                <span className="big-num">{fmtTab(weekly[weekly.length - 1] ?? 0)}</span>
                <span className="small muted">this week</span>
              </div>
              <Bars labels={weekLabels} values={weekly} height={236} format={fmtTab} />
            </Card>
          </div>

          <Card
            title="By project"
            subtitle={`Activity in the selected period, sorted by ${TAB_LABEL[tab].toLowerCase()}`}
            action={<button className="btn sm" onClick={exportCsv} disabled={!sortedRows.length}><Download size={13} /> CSV</button>}
            className="report-projects"
          >
            {sortedRows.length === 0 ? (
              <EmptyState title="No project activity in this period" />
            ) : (
              <div className="table-wrap">
                <table className="table">
                  <thead>
                    <tr>
                      <th>Project</th>
                      <th>Stage</th>
                      <th>Progress</th>
                      <th>{TAB_LABEL[tab]}</th>
                      <th className="right">Hours</th>
                      <th className="right">Revenue</th>
                      <th className="right">Cost</th>
                      <th className="right">Margin</th>
                    </tr>
                  </thead>
                  <tbody>
                    {sortedRows.map((r) => (
                      <tr key={r.p.id}>
                        <td style={{ minWidth: 180 }}>
                          <Link to={`/projects/${r.p.id}`} className="strong">{r.p.name}</Link>
                          <span className="sub">{r.client}</span>
                        </td>
                        <td><Badge tone={stageTone(r.p.stage)}>{r.p.stage}</Badge></td>
                        <td>
                          <div className="inline-bar" style={{ minWidth: 120 }}>
                            <div className="grow"><Progress value={r.p.progress} /></div>
                            <span className="num">{r.p.progress}%</span>
                          </div>
                        </td>
                        <td>
                          <div className="inline-bar">
                            <HBar value={Math.max(0, key(r))} max={maxKey} accent={sortedRows[0] === r && key(r) > 0} />
                          </div>
                        </td>
                        <td className="right num">{fmtNumber(r.hours, 1)}</td>
                        <td className="right num">{money(r.revenue)}</td>
                        <td className="right num">{money(r.cost)}</td>
                        <td className="right num nowrap">
                          <span style={{ color: r.margin < 0 ? 'var(--bad)' : undefined, fontWeight: 600 }}>{money(r.margin)}</span>
                          <span className="sub">{r.revenue ? `${fmtNumber((r.margin / r.revenue) * 100, 0)}%` : '—'}</span>
                        </td>
                      </tr>
                    ))}
                  </tbody>
                  <tfoot>
                    <tr>
                      <td colSpan={4}>Total</td>
                      <td className="right num">{fmtNumber(totals.hours, 1)}</td>
                      <td className="right num">{money(totals.revenue)}</td>
                      <td className="right num">{money(totals.cost)}</td>
                      <td className="right num">{money(totals.margin)}</td>
                    </tr>
                  </tfoot>
                </table>
              </div>
            )}
          </Card>

          <div style={{ height: 14 }} />
          <Card title="By person" subtitle={`Hours logged vs capacity over ${N} weeks`}>
            {people.length === 0 ? (
              <EmptyState title="No crew members" />
            ) : (
              <div>
                {people.map(({ m, hours, cap }) => {
                  const u = cap ? (hours / cap) * 100 : 0;
                  return (
                    <div className="person-row" key={m.id}>
                      <Avatar initials={m.initials} title={m.name} />
                      <div className="ellipsis">
                        <b>{m.name}</b>
                        <span className="sub ellipsis">{m.role}</span>
                      </div>
                      <div className="pr-bar row"><HBar value={hours} max={cap} accent={u > 100} /></div>
                      <div className="right num" style={{ textAlign: 'right' }}>
                        <b>{fmtNumber(u, 0)}%</b>
                        <span className="sub">{fmtNumber(hours, 0)} / {fmtNumber(cap, 0)} h</span>
                      </div>
                    </div>
                  );
                })}
              </div>
            )}
          </Card>
        </>
      )}
    </div>
  );
}
