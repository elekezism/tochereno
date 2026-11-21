import { useState } from 'react';
import type { Client } from '../../data/types';
import { useStore } from '../../data/store';
import { Modal, TextAreaField, TextField, useToast } from '../../components/ui';
import { today } from '../../lib/format';

export function ClientModal({ initial, onClose, onSaved }: { initial?: Client; onClose: () => void; onSaved?: (id: string) => void }) {
  const { create, update } = useStore();
  const toast = useToast();
  const [f, setF] = useState({
    name: initial?.name ?? '',
    company: initial?.company ?? '',
    email: initial?.email ?? '',
    phone: initial?.phone ?? '',
    address: initial?.address ?? '',
    notes: initial?.notes ?? '',
  });
  const [tried, setTried] = useState(false);
  const emailBad = !!f.email.trim() && !/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(f.email.trim());
  const nameBad = !f.name.trim();

  const submit = (e: React.FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (nameBad || emailBad) return;
    const row = {
      name: f.name.trim(),
      company: f.company.trim() || undefined,
      email: f.email.trim(),
      phone: f.phone.trim(),
      address: f.address.trim(),
      notes: f.notes.trim() || undefined,
    };
    if (initial) {
      update('clients', initial.id, row);
      toast('Client updated');
      onSaved?.(initial.id);
    } else {
      const c = create('clients', { ...row, createdAt: today() });
      toast(`${c.name} added`);
      onSaved?.(c.id);
    }
    onClose();
  };

  return (
    <Modal
      title={initial ? 'Edit client' : 'New client'}
      onClose={onClose}
      footer={<><button className="btn" onClick={onClose}>Cancel</button><button className="btn primary" type="submit" form="client-form">{initial ? 'Save' : 'Add client'}</button></>}
    >
      <form id="client-form" className="form-grid" onSubmit={submit} noValidate>
        <TextField label="Name *" value={f.name} autoFocus placeholder="Contact name" onChange={(e) => setF({ ...f, name: e.target.value })} />
        <TextField label="Company" value={f.company} placeholder="Optional" onChange={(e) => setF({ ...f, company: e.target.value })} />
        {tried && nameBad && <div className="error-text full">Enter the client’s name.</div>}
        <TextField label="Email" type="email" value={f.email} onChange={(e) => setF({ ...f, email: e.target.value })} />
        <TextField label="Phone" type="tel" value={f.phone} onChange={(e) => setF({ ...f, phone: e.target.value })} />
        {tried && emailBad && <div className="error-text full">That email address doesn’t look right.</div>}
        <TextField label="Address" className="full" value={f.address} onChange={(e) => setF({ ...f, address: e.target.value })} />
        <TextAreaField label="Notes" className="full" value={f.notes} placeholder="Access, preferences, anything the crew should know" onChange={(e) => setF({ ...f, notes: e.target.value })} />
      </form>
    </Modal>
  );
}
