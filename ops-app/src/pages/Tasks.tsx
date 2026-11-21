import { useState } from 'react';
import { Link } from 'react-router-dom';
import { Plus, GripVertical, Calendar, Check, ListChecks } from 'lucide-react';
import { useLookup, useStore } from '../data/store';
import type { Task, TaskStatus } from '../data/types';
import { Card, EmptyState, MemberAvatar, PageHeader, Segmented, useToast } from '../components/ui';
import { fmtDate, today } from '../lib/format';
import TaskModal from './ops/TaskModal';
import { TASK_COLUMNS } from './ops/helpers';
import { PriorityBadge } from './ops/bits';
import { useColumnDrag } from './ops/useColumnDrag';
import '../styles/ops.css';

type View = 'board' | 'list';
const VIEW_KEY = 'toche-ops.tasks.view';
const PRIORITY_RANK = { high: 0, medium: 1, low: 2 } as const;

export default function Tasks() {
  const { db, update } = useStore();
  const project = useLookup('projects');
  const toast = useToast();
  const [view, setViewState] = useState<View>(() => {
    try { return localStorage.getItem(VIEW_KEY) === 'list' ? 'list' : 'board'; } catch { return 'board'; }
  });
  const [projectId, setProjectId] = useState('');
  const [assignee, setAssignee] = useState('');
  const [modal, setModal] = useState<{ task?: Task; initial?: Partial<Task> } | null>(null);
  const t = today();

  const setView = (v: View) => {
    setViewState(v);
    try { localStorage.setItem(VIEW_KEY, v); } catch { /* ignore */ }
  };

  const visible = db.tasks
    .filter((x) => (!projectId || x.projectId === projectId) && (!assignee || (assignee === '__none' ? !x.assigneeId : x.assigneeId === assignee)))
    .sort((a, b) => (a.dueDate === b.dueDate ? PRIORITY_RANK[a.priority] - PRIORITY_RANK[b.priority] : a.dueDate < b.dueDate ? -1 : 1));
  const overdue = visible.filter((x) => x.status !== 'done' && x.dueDate < t).length;

  const setStatus = (task: Task, status: TaskStatus) => {
    if (task.status === status) return;
    update('tasks', task.id, { status });
    toast(`“${task.title}” → ${TASK_COLUMNS.find((c) => c.status === status)?.label}`);
  };

  const { drag, onPointerDown, justDragged } = useColumnDrag((id, col) => {
    const task = db.tasks.find((x) => x.id === id);
    if (task) setStatus(task, col as TaskStatus);
  });

  const card = (task: Task, ghost = false) => {
    const late = task.status !== 'done' && task.dueDate < t;
    const p = project(task.projectId);
    return (
      <div
        key={task.id}
        className={`o-kcard ${late ? 'o-overdue-card' : ''} ${!ghost && drag?.id === task.id ? 'o-ghosted' : ''}`}
        data-task={task.id}
        role="button"
        tabIndex={0}
        onPointerDown={ghost ? undefined : (e) => onPointerDown(e, task.id)}
        onClick={() => !ghost && !justDragged() && setModal({ task })}
        onKeyDown={(e) => e.key === 'Enter' && setModal({ task })}
      >
        <span className="o-grip" data-grip aria-hidden><GripVertical size={14} /></span>
        <div className="o-kcard-title" style={task.status === 'done' ? { textDecoration: 'line-through', color: 'var(--muted)' } : undefined}>{task.title}</div>
        <div className="tiny muted ellipsis">{p?.name ?? 'No project'}</div>
        <div className="spread">
          <span className="row tiny" style={{ gap: 6 }}>
            <span className={`row num ${late ? 'o-overdue' : 'muted'}`} style={{ gap: 4, fontWeight: late ? 600 : 400 }}><Calendar size={12} /> {late ? 'Overdue · ' : ''}{fmtDate(task.dueDate)}</span>
            <PriorityBadge p={task.priority} />
          </span>
          <MemberAvatar id={task.assigneeId} />
        </div>
      </div>
    );
  };

  const dragged = drag ? db.tasks.find((x) => x.id === drag.id) : undefined;

  return (
    <div className="ops">
      <PageHeader
        title="Tasks"
        subtitle={<>{visible.filter((x) => x.status !== 'done').length} open{overdue ? <> · <span className="o-overdue">{overdue} overdue</span></> : null}</>}
        actions={
          <>
            <Segmented value={view} onChange={setView} options={[{ value: 'board', label: 'Board' }, { value: 'list', label: 'List' }]} />
            <button className="btn primary" onClick={() => setModal({ initial: { projectId: projectId || undefined, assigneeId: assignee && assignee !== '__none' ? assignee : undefined } })}><Plus size={15} /> New task</button>
          </>
        }
      />
      <div className="o-toolbar fade-in">
        <select className="select" style={{ width: 'auto', maxWidth: '100%', borderRadius: 999 }} value={projectId} onChange={(e) => setProjectId(e.target.value)} aria-label="Filter by project">
          <option value="">All projects</option>
          {db.projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
        </select>
        <select className="select" style={{ width: 'auto', maxWidth: '100%', borderRadius: 999 }} value={assignee} onChange={(e) => setAssignee(e.target.value)} aria-label="Filter by assignee">
          <option value="">Everyone</option>
          <option value="__none">Unassigned</option>
          {db.team.map((m) => <option key={m.id} value={m.id}>{m.name}</option>)}
        </select>
        {(projectId || assignee) && <button className="btn ghost sm" onClick={() => { setProjectId(''); setAssignee(''); }}>Clear filters</button>}
      </div>

      {db.tasks.length === 0 ? (
        <Card><EmptyState icon={<ListChecks size={28} />} title="No tasks yet" hint="Add to-dos for your jobs and drag them across as work moves." action={<button className="btn primary" onClick={() => setModal({})}><Plus size={14} /> New task</button>} /></Card>
      ) : view === 'board' ? (
        <div className="o-board-scroll fade-in">
          <div className="o-board o-cols-3b">
            {TASK_COLUMNS.map((c) => {
              const list = visible.filter((x) => x.status === c.status);
              return (
                <div key={c.status} className={`o-col ${drag?.over === c.status ? 'over' : ''}`} data-col={c.status} data-status={c.status}>
                  <div className="o-col-head">
                    <span className="row" style={{ gap: 8 }}>{c.label} <span className="count">{list.length}</span></span>
                    <button className="btn ghost icon sm" aria-label={`New task in ${c.label}`} onClick={() => setModal({ initial: { status: c.status, projectId: projectId || undefined } })}><Plus size={14} /></button>
                  </div>
                  {list.map((task) => card(task))}
                  {list.length === 0 && <div className="o-col-empty">Drop a task here</div>}
                </div>
              );
            })}
          </div>
        </div>
      ) : (
        <Card style={{ padding: 0 }} className="fade-in">
          <div className="table-wrap" style={{ margin: 0 }}>
            <table className="table">
              <thead>
                <tr><th style={{ width: 36, paddingLeft: 16 }} /><th>Task</th><th>Project</th><th>Assignee</th><th>Due</th><th>Priority</th><th style={{ paddingRight: 16 }}>Status</th></tr>
              </thead>
              <tbody>
                {visible.map((task) => {
                  const late = task.status !== 'done' && task.dueDate < t;
                  return (
                    <tr key={task.id} className="clickable" onClick={() => setModal({ task })}>
                      <td style={{ paddingLeft: 16 }}>
                        <button className={`o-check ${task.status === 'done' ? 'on' : ''}`} aria-label={task.status === 'done' ? 'Mark as to do' : 'Mark as done'} onClick={(e) => { e.stopPropagation(); setStatus(task, task.status === 'done' ? 'todo' : 'done'); }}>
                          {task.status === 'done' && <Check size={13} />}
                        </button>
                      </td>
                      <td style={{ fontWeight: 500, minWidth: 180, ...(task.status === 'done' ? { textDecoration: 'line-through', color: 'var(--muted)' } : {}) }}>{task.title}</td>
                      <td style={{ minWidth: 140 }}><Link className="o-link" to={`/projects/${task.projectId}`} onClick={(e) => e.stopPropagation()}>{project(task.projectId)?.name ?? '—'}</Link></td>
                      <td><MemberAvatar id={task.assigneeId} /></td>
                      <td className={`num ${late ? 'o-overdue' : ''}`} style={{ whiteSpace: 'nowrap', fontWeight: late ? 600 : 400 }}>{fmtDate(task.dueDate)}</td>
                      <td><PriorityBadge p={task.priority} /></td>
                      <td style={{ paddingRight: 16 }} onClick={(e) => e.stopPropagation()}>
                        <select className="select" style={{ padding: '4px 8px', width: 'auto' }} value={task.status} onChange={(e) => setStatus(task, e.target.value as TaskStatus)} aria-label="Status">
                          {TASK_COLUMNS.map((c) => <option key={c.status} value={c.status}>{c.label}</option>)}
                        </select>
                      </td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
            {visible.length === 0 && <EmptyState title="No tasks match these filters" />}
          </div>
        </Card>
      )}

      {drag && dragged && <div className="o-drag-ghost" style={{ left: drag.x, top: drag.y, width: drag.w }}>{card(dragged, true)}</div>}
      {modal && <TaskModal task={modal.task} initial={modal.initial} onClose={() => setModal(null)} />}
    </div>
  );
}
