import { useEffect, useState } from 'react';
import { useNavigate, useSearchParams } from 'react-router-dom';
import { Plus, Search, Pencil, Trash2, GripVertical, HardHat, Calendar } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import { PROJECT_STAGES, type Project, type ProjectStage } from '../data/types';
import { Badge, Card, ConfirmDialog, EmptyState, MemberAvatar, PageHeader, Progress, Segmented, stageTone, useToast } from '../components/ui';
import { fmtDate, fmtMoney, today } from '../lib/format';
import ProjectModal from './ops/ProjectModal';
import { matches, projectCosts } from './ops/helpers';
import { useColumnDrag } from './ops/useColumnDrag';
import '../styles/ops.css';

type View = 'list' | 'board';
const VIEW_KEY = 'toche-ops.projects.view';

export default function Projects() {
  const { db, update, remove } = useStore();
  const client = useLookup('clients');
  const navigate = useNavigate();
  const toast = useToast();
  const [params, setParams] = useSearchParams();
  const [view, setViewState] = useState<View>(() => {
    try { return localStorage.getItem(VIEW_KEY) === 'board' ? 'board' : 'list'; } catch { return 'list'; }
  });
  const [stage, setStage] = useState<ProjectStage | 'All'>('All');
  const [q, setQ] = useState('');
  const [editing, setEditing] = useState<{ project?: Project; stage?: ProjectStage } | null>(null);
  const [deleting, setDeleting] = useState<Project | null>(null);
  const cur = db.settings.currency;
  const t = today();

  const setView = (v: View) => {
    setViewState(v);
    try { localStorage.setItem(VIEW_KEY, v); } catch { /* ignore */ }
  };

  useEffect(() => {
    const s = params.get('stage');
    if (s && (PROJECT_STAGES as string[]).includes(s)) setStage(s as ProjectStage);
    if (params.get('new') === '1') {
      setEditing({});
      setParams({}, { replace: true });
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [params]);

  const searched = db.projects.filter((p) => !q.trim() || matches(q, p.name, p.address, p.type, client(p.clientId)?.name, client(p.clientId)?.company));
  const visible = searched.filter((p) => stage === 'All' || p.stage === stage).sort((a, b) => ((a.stage === 'Complete') !== (b.stage === 'Complete') ? (a.stage === 'Complete' ? 1 : -1) : a.endDate < b.endDate ? -1 : 1));
  const counts = new Map<string, number>();
  for (const p of searched) counts.set(p.stage, (counts.get(p.stage) ?? 0) + 1);

  const { drag, onPointerDown, justDragged } = useColumnDrag((id, col) => {
    const p = db.projects.find((x) => x.id === id);
    if (!p || p.stage === col) return;
    const next = col as ProjectStage;
    update('projects', id, { stage: next, ...(next === 'Complete' ? { progress: 100 } : {}) });
    toast(`${p.name} → ${next}`);
  });

  const pipeline = db.projects.filter((p) => p.stage !== 'Complete').reduce((s, p) => s + p.contractValue, 0);

  return (
    <div className="ops">
      <PageHeader
        title="Projects"
        subtitle={`${db.projects.length} jobs · ${fmtMoney(pipeline, cur, true)} open contract value`}
        actions={
          <>
            <Segmented value={view} onChange={setView} options={[{ value: 'list', label: 'List' }, { value: 'board', label: 'Board' }]} />
            <button className="btn primary" onClick={() => setEditing({})}><Plus size={15} /> New project</button>
          </>
        }
      />

      <div className="o-toolbar fade-in">
        <div className="o-pills" role="tablist" aria-label="Filter by stage">
          <button role="tab" aria-selected={stage === 'All'} className={`o-pill ${stage === 'All' ? 'on' : ''}`} onClick={() => setStage('All')}>
            All <span className="count">{searched.length}</span>
          </button>
          {PROJECT_STAGES.map((s) => (
            <button key={s} role="tab" aria-selected={stage === s} className={`o-pill ${stage === s ? 'on' : ''}`} onClick={() => setStage(s)}>
              {s} <span className="count">{counts.get(s) ?? 0}</span>
            </button>
          ))}
        </div>
        <label className="o-search-box">
          <Search size={14} className="muted" />
          <input value={q} onChange={(e) => setQ(e.target.value)} placeholder="Filter jobs…" aria-label="Filter projects" />
        </label>
      </div>

      {db.projects.length === 0 ? (
        <Card><EmptyState icon={<HardHat size={28} />} title="No projects yet" hint="Create your first job to start planning crew and tracking costs." action={<button className="btn primary" onClick={() => setEditing({})}><Plus size={14} /> New project</button>} /></Card>
      ) : view === 'list' ? (
        <Card className="o-plist" style={{ padding: 0 }}>
          <div className="o-list-row o-list-head">
            <span>Project</span><span className="o-c-client">Client</span><span className="o-c-stage">Stage</span><span className="o-c-progress">Progress</span><span className="o-c-due">Due</span><span className="o-c-value" style={{ textAlign: 'right' }}>Contract</span><span className="o-c-actions" />
          </div>
          {visible.length === 0 && <EmptyState title="No projects match" hint="Try another stage or clear the filter." />}
          {visible.map((p) => {
            const late = p.endDate < t && p.stage !== 'Complete';
            return (
              <div key={p.id} className="o-list-row" role="link" tabIndex={0} onClick={() => navigate(`/projects/${p.id}`)} onKeyDown={(e) => e.key === 'Enter' && navigate(`/projects/${p.id}`)}>
                <div className="row" style={{ minWidth: 0 }}>
                  <MemberAvatar id={p.managerId} />
                  <div style={{ minWidth: 0 }}>
                    <div className="ellipsis" style={{ fontWeight: 600 }}>{p.name}</div>
                    <div className="tiny muted ellipsis">{p.type} · {p.address || 'No address'}</div>
                  </div>
                </div>
                <span className="o-c-client ellipsis">{client(p.clientId)?.name ?? '—'}</span>
                <span className="o-c-stage"><Badge tone={stageTone(p.stage)}>{p.stage}</Badge></span>
                <div className="o-c-progress row"><Progress value={p.progress} /><span className="num tiny muted" style={{ width: 32, textAlign: 'right' }}>{p.progress}%</span></div>
                <span className={`o-c-due num small ${late ? 'o-overdue' : ''}`}>{fmtDate(p.endDate)}</span>
                <span className="o-c-value num" style={{ textAlign: 'right', fontWeight: 500 }}>{fmtMoney(p.contractValue, cur)}</span>
                <span className="o-c-actions row" style={{ gap: 2, justifyContent: 'flex-end' }}>
                  <button className="btn ghost icon" aria-label={`Edit ${p.name}`} onClick={(e) => { e.stopPropagation(); setEditing({ project: p }); }}><Pencil size={14} /></button>
                  <button className="btn ghost icon" aria-label={`Delete ${p.name}`} onClick={(e) => { e.stopPropagation(); setDeleting(p); }}><Trash2 size={14} /></button>
                </span>
              </div>
            );
          })}
        </Card>
      ) : (
        <div className="o-board-scroll fade-in">
          <div className="o-board">
            {PROJECT_STAGES.filter((s) => stage === 'All' || s === stage).map((s) => {
              const list = visible.filter((p) => p.stage === s);
              const value = list.reduce((sum, p) => sum + p.contractValue, 0);
              return (
                <div key={s} className={`o-col ${drag?.over === s ? 'over' : ''}`} data-col={s}>
                  <div className="o-col-head">
                    <span className="row" style={{ gap: 8 }}>{s} <span className="count">{list.length}</span></span>
                    <button className="btn ghost icon sm" aria-label={`New project in ${s}`} onClick={() => setEditing({ stage: s })}><Plus size={14} /></button>
                  </div>
                  {list.length > 0 && <div className="tiny muted num" style={{ padding: '0 6px' }}>{fmtMoney(value, cur, true)}</div>}
                  {list.map((p) => (
                    projectCard(p, { ghosted: drag?.id === p.id, onPointerDown: (e) => onPointerDown(e, p.id), onClick: () => !justDragged() && navigate(`/projects/${p.id}`) })
                  ))}
                  {list.length === 0 && <div className="o-col-empty">Drop a job here</div>}
                </div>
              );
            })}
          </div>
        </div>
      )}

      {drag && (() => {
        const p = db.projects.find((x) => x.id === drag.id);
        return p ? <div className="o-drag-ghost" style={{ left: drag.x, top: drag.y, width: drag.w }}>projectCard(p)</div> : null;
      })()}

      {editing && <ProjectModal project={editing.project} defaultStage={editing.stage} onClose={() => setEditing(null)} />}
      {deleting && (
        <ConfirmDialog
          title="Delete project?"
          message={`“${deleting.name}” and its bookings, tasks, invoices, costs and documents will be permanently removed.`}
          onCancel={() => setDeleting(null)}
          onConfirm={() => { remove('projects', deleting.id); toast('Project deleted'); setDeleting(null); }}
        />
      )}
    </div>
  );

  function projectCard(p: Project, { ghosted, onPointerDown, onClick }: { ghosted?: boolean; onPointerDown?: (e: React.PointerEvent<HTMLElement>) => void; onClick?: () => void } = {}) {
    const c = projectCosts(db, p.id);
    const late = p.endDate < t && p.stage !== 'Complete';
    return (
      <div key={p.id} className={`o-kcard ${ghosted ? 'o-ghosted' : ''}`} onPointerDown={onPointerDown} onClick={onClick} role="link" tabIndex={0} onKeyDown={(e) => e.key === 'Enter' && onClick?.()}>
        <span className="o-grip" data-grip aria-hidden><GripVertical size={14} /></span>
        <div className="o-kcard-title">{p.name}</div>
        <div className="tiny muted ellipsis">{client(p.clientId)?.name ?? '—'} · {p.type}</div>
        <div className="row"><Progress value={p.progress} /><span className="tiny num muted">{p.progress}%</span></div>
        <div className="spread tiny">
          <span className={`row num ${late ? 'o-overdue' : 'muted'}`} style={{ gap: 4 }}><Calendar size={12} /> {fmtDate(p.endDate)}</span>
          <span className="num" style={{ fontWeight: 600 }}>{fmtMoney(p.contractValue, cur, true)}</span>
        </div>
        {c.actual > 0 && (
          <div className="tiny muted num">Cost {fmtMoney(c.actual, cur, true)} · margin <span style={{ color: c.margin < 0 ? 'var(--bad)' : 'var(--ink)' }}>{Math.round(c.marginPct)}%</span></div>
        )}
      </div>
    );
  }
}
