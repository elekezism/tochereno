import { useState } from 'react';
import { Trash2 } from 'lucide-react';
import { useStore } from '../../data/store';
import type { Task, TaskStatus } from '../../data/types';
import { ConfirmDialog, Modal, SelectField, TextField, useToast } from '../../components/ui';
import { addDays, today } from '../../lib/format';
import { TASK_COLUMNS } from './helpers';

export default function TaskModal({ task, initial, onClose }: { task?: Task; initial?: Partial<Task>; onClose: () => void }) {
  const { db, create, update, remove } = useStore();
  const toast = useToast();
  const [f, setF] = useState<Omit<Task, 'id'>>(() => ({
    title: task?.title ?? '',
    projectId: task?.projectId ?? initial?.projectId ?? db.projects.find((p) => p.stage !== 'Complete')?.id ?? db.projects[0]?.id ?? '',
    assigneeId: task?.assigneeId ?? initial?.assigneeId,
    dueDate: task?.dueDate ?? initial?.dueDate ?? addDays(today(), 3),
    status: task?.status ?? initial?.status ?? 'todo',
    priority: task?.priority ?? 'medium',
  }));
  const [errors, setErrors] = useState<Record<string, string>>({});
  const [confirm, setConfirm] = useState(false);
  const set = <K extends keyof typeof f>(k: K, v: (typeof f)[K]) => setF((x) => ({ ...x, [k]: v }));

  const save = () => {
    const e: Record<string, string> = {};
    if (!f.title.trim()) e.title = 'Describe the task.';
    if (!f.projectId) e.projectId = 'Pick a project.';
    if (!f.dueDate) e.dueDate = 'Pick a due date.';
    setErrors(e);
    if (Object.keys(e).length) return;
    const row = { ...f, title: f.title.trim() };
    if (task) {
      update('tasks', task.id, row);
      toast('Task saved');
    } else {
      create('tasks', row);
      toast('Task added');
    }
    onClose();
  };

  if (confirm && task) {
    return (
      <ConfirmDialog
        title="Delete task?"
        message={`“${task.title}” will be removed.`}
        onCancel={() => setConfirm(false)}
        onConfirm={() => {
          remove('tasks', task.id);
          toast('Task deleted');
          onClose();
        }}
      />
    );
  }

  return (
    <Modal
      title={task ? 'Edit task' : 'New task'}
      onClose={onClose}
      footer={
        <>
          {task && (
            <button className="btn ghost danger" style={{ marginRight: 'auto' }} onClick={() => setConfirm(true)}>
              <Trash2 size={14} /> Delete
            </button>
          )}
          <button className="btn" onClick={onClose}>Cancel</button>
          <button className="btn primary" onClick={save} disabled={!db.projects.length}>{task ? 'Save' : 'Add task'}</button>
        </>
      }
    >
      {!db.projects.length ? (
        <p className="muted">Create a project first — every task belongs to a job.</p>
      ) : (
        <form className="form-grid" onSubmit={(e) => { e.preventDefault(); save(); }}>
          <div className="full">
            <TextField label="Task *" name="title" value={f.title} autoFocus onChange={(e) => set('title', e.target.value)} placeholder="e.g. Order hinges" />
            {errors.title && <div className="o-field-error">{errors.title}</div>}
          </div>
          <SelectField label="Project *" name="projectId" value={f.projectId} onChange={(e) => set('projectId', e.target.value)}>
            {db.projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
          </SelectField>
          <SelectField label="Assignee" name="assigneeId" value={f.assigneeId ?? ''} onChange={(e) => set('assigneeId', e.target.value || undefined)}>
            <option value="">Unassigned</option>
            {db.team.map((m) => <option key={m.id} value={m.id}>{m.name}</option>)}
          </SelectField>
          <div>
            <TextField label="Due date *" type="date" name="dueDate" value={f.dueDate} onChange={(e) => set('dueDate', e.target.value)} />
            {errors.dueDate && <div className="o-field-error">{errors.dueDate}</div>}
          </div>
          <SelectField label="Priority" name="priority" value={f.priority} onChange={(e) => set('priority', e.target.value as Task['priority'])}>
            <option value="low">Low</option>
            <option value="medium">Medium</option>
            <option value="high">High</option>
          </SelectField>
          <SelectField label="Status" name="status" value={f.status} onChange={(e) => set('status', e.target.value as TaskStatus)}>
            {TASK_COLUMNS.map((c) => <option key={c.status} value={c.status}>{c.label}</option>)}
          </SelectField>
          <button type="submit" hidden />
        </form>
      )}
    </Modal>
  );
}
