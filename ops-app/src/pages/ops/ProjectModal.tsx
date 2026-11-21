import { useState } from 'react';
import { useStore } from '../../data/store';
import { PROJECT_STAGES, PROJECT_TYPES, type Project, type ProjectStage } from '../../data/types';
import { Modal, SelectField, TextAreaField, TextField, useToast } from '../../components/ui';
import { addDays, today } from '../../lib/format';

const NEW_CLIENT = '__new__';

// Create or edit a project. Calls onSaved with the saved project id.
export default function ProjectModal({ project, defaultStage, onClose, onSaved }: { project?: Project; defaultStage?: ProjectStage; onClose: () => void; onSaved?: (id: string) => void }) {
  const { db, create, update } = useStore();
  const toast = useToast();
  const t = today();
  const [f, setF] = useState({
    name: project?.name ?? '',
    clientId: project?.clientId ?? db.clients[0]?.id ?? NEW_CLIENT,
    address: project?.address ?? '',
    type: project?.type ?? PROJECT_TYPES[0],
    stage: project?.stage ?? defaultStage ?? 'Lead',
    startDate: project?.startDate ?? addDays(t, 14),
    endDate: project?.endDate ?? addDays(t, 44),
    contractValue: String(project?.contractValue ?? ''),
    budget: String(project?.budget ?? ''),
    progress: project?.progress ?? 0,
    managerId: project?.managerId ?? db.team[0]?.id ?? '',
    notes: project?.notes ?? '',
  });
  const [newClient, setNewClient] = useState({ name: '', email: '', phone: '' });
  const [errors, setErrors] = useState<Record<string, string>>({});
  const set = <K extends keyof typeof f>(k: K, v: (typeof f)[K]) => setF((x) => ({ ...x, [k]: v }));

  const save = () => {
    const e: Record<string, string> = {};
    if (!f.name.trim()) e.name = 'Name the project.';
    if (f.clientId === NEW_CLIENT && !newClient.name.trim()) e.client = 'Enter the client’s name.';
    if (!f.startDate) e.startDate = 'Pick a start date.';
    if (!f.endDate) e.endDate = 'Pick an end date.';
    else if (f.startDate && f.endDate < f.startDate) e.endDate = 'End date is before the start.';
    const cv = Number(f.contractValue || 0);
    const bd = Number(f.budget || 0);
    if (!Number.isFinite(cv) || cv < 0) e.contractValue = 'Enter a positive amount.';
    if (!Number.isFinite(bd) || bd < 0) e.budget = 'Enter a positive amount.';
    setErrors(e);
    if (Object.keys(e).length) return;

    let clientId = f.clientId;
    if (clientId === NEW_CLIENT) {
      const c = create('clients', { name: newClient.name.trim(), email: newClient.email.trim(), phone: newClient.phone.trim(), address: f.address.trim(), createdAt: t });
      clientId = c.id;
    }
    const row = {
      name: f.name.trim(),
      clientId,
      address: f.address.trim(),
      type: f.type,
      stage: f.stage,
      startDate: f.startDate,
      endDate: f.endDate,
      contractValue: cv,
      budget: bd,
      progress: f.stage === 'Complete' ? 100 : f.progress,
      managerId: f.managerId,
      notes: f.notes.trim() || undefined,
    };
    if (project) {
      update('projects', project.id, row);
      toast('Project saved');
      onSaved?.(project.id);
    } else {
      const p = create('projects', { ...row, createdAt: t });
      toast('Project created');
      onSaved?.(p.id);
    }
    onClose();
  };

  const err = (k: string) => errors[k] && <div className="o-field-error">{errors[k]}</div>;

  return (
    <Modal
      wide
      title={project ? 'Edit project' : 'New project'}
      onClose={onClose}
      footer={
        <>
          <button className="btn" onClick={onClose}>Cancel</button>
          <button className="btn primary" onClick={save}>{project ? 'Save changes' : 'Create project'}</button>
        </>
      }
    >
      <form className="form-grid" onSubmit={(e) => { e.preventDefault(); save(); }}>
        <div className="full">
          <TextField label="Project name *" name="name" value={f.name} autoFocus onChange={(e) => set('name', e.target.value)} placeholder="e.g. Elm St basement finish" />
          {err('name')}
        </div>
        <SelectField label="Client *" name="clientId" value={f.clientId} onChange={(e) => set('clientId', e.target.value)}>
          {db.clients.map((c) => <option key={c.id} value={c.id}>{c.name}{c.company ? ` · ${c.company}` : ''}</option>)}
          <option value={NEW_CLIENT}>+ New client…</option>
        </SelectField>
        <TextField label="Site address" name="address" value={f.address} onChange={(e) => set('address', e.target.value)} placeholder="Street, unit" />
        {f.clientId === NEW_CLIENT && (
          <div className="full form-grid o-sub-form">
            <div>
              <TextField label="New client name *" name="clientName" value={newClient.name} onChange={(e) => setNewClient((c) => ({ ...c, name: e.target.value }))} />
              {err('client')}
            </div>
            <TextField label="Client email" type="email" value={newClient.email} onChange={(e) => setNewClient((c) => ({ ...c, email: e.target.value }))} />
            <TextField label="Client phone" value={newClient.phone} onChange={(e) => setNewClient((c) => ({ ...c, phone: e.target.value }))} />
          </div>
        )}
        <SelectField label="Type" name="type" value={f.type} onChange={(e) => set('type', e.target.value as Project['type'])}>
          {PROJECT_TYPES.map((x) => <option key={x}>{x}</option>)}
        </SelectField>
        <SelectField label="Stage" name="stage" value={f.stage} onChange={(e) => set('stage', e.target.value as ProjectStage)}>
          {PROJECT_STAGES.map((x) => <option key={x}>{x}</option>)}
        </SelectField>
        <div>
          <TextField label="Start date *" type="date" name="startDate" value={f.startDate} onChange={(e) => set('startDate', e.target.value)} />
          {err('startDate')}
        </div>
        <div>
          <TextField label="Due date *" type="date" name="endDate" value={f.endDate} onChange={(e) => set('endDate', e.target.value)} />
          {err('endDate')}
        </div>
        <div>
          <TextField label={`Contract value (${db.settings.currency})`} type="number" min={0} step="100" name="contractValue" value={f.contractValue} onChange={(e) => set('contractValue', e.target.value)} />
          {err('contractValue')}
        </div>
        <div>
          <TextField label={`Cost budget (${db.settings.currency})`} type="number" min={0} step="100" name="budget" value={f.budget} onChange={(e) => set('budget', e.target.value)} />
          {err('budget')}
        </div>
        <SelectField label="Project manager" name="managerId" value={f.managerId} onChange={(e) => set('managerId', e.target.value)}>
          {!db.team.length && <option value="">No team members yet</option>}
          {db.team.map((m) => <option key={m.id} value={m.id}>{m.name}</option>)}
        </SelectField>
        <label className="field">
          <span>Progress · {f.progress}%</span>
          <input type="range" min={0} max={100} step={5} value={f.progress} onChange={(e) => set('progress', Number(e.target.value))} className="o-range" />
        </label>
        <TextAreaField className="full" label="Notes" value={f.notes} onChange={(e) => set('notes', e.target.value)} />
        <button type="submit" hidden />
      </form>
    </Modal>
  );
}
