import { useCallback, useEffect, useRef, useState, type PointerEvent as ReactPointerEvent } from 'react';

// Pointer-based drag between drop zones marked with data-col="<key>".
// Mouse/pen: drag the whole card. Touch: drag from an element marked data-grip,
// so the page can still be scrolled by touching a card elsewhere.

export interface DragState {
  id: string;
  x: number;
  y: number;
  w: number;
  over: string | null;
}

export function useColumnDrag(onDrop: (id: string, col: string) => void) {
  const [drag, setDrag] = useState<DragState | null>(null);
  const lastDragEnd = useRef(0);
  const cleanup = useRef<(() => void) | null>(null);
  const dropRef = useRef(onDrop);
  dropRef.current = onDrop;

  useEffect(() => () => cleanup.current?.(), []);

  const onPointerDown = useCallback((e: ReactPointerEvent<HTMLElement>, id: string) => {
    if (e.button !== 0) return;
    const target = e.target as HTMLElement;
    if (target.closest('button, a, input, select, textarea, label') && !target.closest('[data-grip]')) return;
    if (e.pointerType === 'touch' && !target.closest('[data-grip]')) return;
    const rect = e.currentTarget.getBoundingClientRect();
    const sx = e.clientX;
    const sy = e.clientY;
    const offX = sx - rect.left;
    const offY = sy - rect.top;
    let active = false;
    const colAt = (x: number, y: number) => document.elementFromPoint(x, y)?.closest<HTMLElement>('[data-col]')?.dataset.col ?? null;
    const move = (ev: PointerEvent) => {
      if (!active && Math.hypot(ev.clientX - sx, ev.clientY - sy) < 5) return;
      active = true;
      ev.preventDefault();
      setDrag({ id, x: ev.clientX - offX, y: ev.clientY - offY, w: rect.width, over: colAt(ev.clientX, ev.clientY) });
    };
    const up = (ev: PointerEvent) => {
      stop();
      if (!active) return;
      lastDragEnd.current = Date.now();
      const col = ev.type === 'pointerup' ? colAt(ev.clientX, ev.clientY) : null;
      setDrag(null);
      if (col) dropRef.current(id, col);
    };
    const stop = () => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', up);
      window.removeEventListener('pointercancel', up);
      cleanup.current = null;
    };
    cleanup.current?.();
    cleanup.current = stop;
    window.addEventListener('pointermove', move, { passive: false });
    window.addEventListener('pointerup', up);
    window.addEventListener('pointercancel', up);
  }, []);

  // Call from a card's onClick: true right after a drag, so the drop doesn't also open the card.
  const justDragged = useCallback(() => Date.now() - lastDragEnd.current < 250, []);

  return { drag, onPointerDown, justDragged };
}
